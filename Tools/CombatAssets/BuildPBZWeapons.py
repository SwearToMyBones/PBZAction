"""UE 5.8 Editor script: Generic, data-driven PBZ multi-weapon builder.
Reads Reference/PBZ_Combat/Weapons/<WeaponKey>_spec.json + retargeted_manifest.json:
  1. Imports weapon StaticMesh GLB + PBR textures (BC/N/ARM) into /Game/Combat/Weapons/<WeaponKey>/
     and creates M_<WeaponKey> (with molten blade emissive for ChiRen).
  2. Builds all UCombatAbilityDefinition assets using authentic PBZ GA timings, multi-hit windows,
     MotionWarp, GravityScale (for AirAttackA/B), auto RootMotion scale from PSA audit, and MinTargetSpacing.
  3. Builds DA_AbilityRegistry_<WeaponKey>, DT_ComboDefinitions_<WeaponKey>, DA_Combo_<WeaponKey>
     (validated to 0 errors), and DA_Weapon_<WeaponKey> (with per-weapon frame-0 idle grip & handle bounds).
  4. Always builds/refreshes DA_Weapon_HeiMoShang and wires the full ordered WeaponLoadout onto BP_PBZPlayerCharacter."""

import json
import math
import os
import struct
from pathlib import Path
import unreal as u
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from WeaponCarry import apply_defaults as apply_carry_defaults

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
manifest = {m["stem"]: m for m in json.loads((project / "Reference/PBZ_Combat/retargeted_manifest.json").read_text(encoding="utf-8"))}

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

data_dir = "/Game/Combat/Data"
weapons_data_dir = "/Game/Combat/Data/Weapons"
for d in (data_dir, weapons_data_dir):
    lib.make_directory(d)

niagara_trail = (
    lib.load_asset("/Game/Traversal/Presentation/FX/NS_SurfaceContact")
    if lib.does_asset_exist("/Game/Traversal/Presentation/FX/NS_SurfaceContact")
    else None
)


def tag(name: str):
    t = u.GameplayTag()
    t.import_text(f'(TagName="{name}")')
    return t


def tag_container(names):
    c = u.GameplayTagContainer()
    if names:
        inner = ",".join(f'(TagName="{n}")' for n in names)
        c.import_text(f'(GameplayTags=({inner}))')
    return c


def make_or_replace(name, folder, cls, factory):
    path = f"{folder}/{name}"
    if lib.does_asset_exist(path):
        existing = lib.load_asset(path)
        if existing and isinstance(existing, cls):
            return existing
        lib.delete_asset(path)
    asset = tools.create_asset(name, folder, cls, factory)
    assert asset, f"Failed to create {path}"
    return asset


def measure_psa_rm_max(psa_path: Path) -> float:
    raw = psa_path.read_bytes()
    ch, off = {}, 0
    while off + 32 <= len(raw):
        n, _, sz, cnt = struct.unpack_from("<20siii", raw, off)
        off += 32
        ch[n.rstrip(b"\0")] = (off, sz, cnt)
        off += sz * cnt
    bo, bs, bc = ch[b"BONENAMES"]
    names = [raw[bo + i * bs : bo + i * bs + 64].split(b"\0")[0].decode("utf-8", "ignore").lower() for i in range(bc)]
    ko, ks, kt = ch[b"ANIMKEYS"]
    frames = kt // bc
    j_rt = names.index("root") if "root" in names else 0
    x0, y0, z0 = struct.unpack_from("<3f", raw, ko + j_rt * ks)
    max_d = 0.0
    for f in range(frames):
        x, y, z = struct.unpack_from("<3f", raw, ko + (f * bc + j_rt) * ks)
        d = math.sqrt((x - x0) ** 2 + (y - y0) ** 2 + (z - z0) ** 2)
        if d > max_d:
            max_d = d
    return max_d


def load_ga_objs_recursive(ga_key: str, visited=None):
    if visited is None:
        visited = set()
    if not ga_key or ga_key in visited:
        return {}
    visited.add(ga_key)
    ga_dir = project / "Reference/PBZ_Combat/Logic" / ga_key
    objs = {}
    if ga_dir.is_dir():
        for jf in ga_dir.glob("*.json"):
            parts = jf.name.split(".")
            if len(parts) >= 3 and parts[1].isdigit():
                try:
                    objs[int(parts[1])] = json.loads(jf.read_text(encoding="utf-8-sig"))
                except Exception:
                    pass
    has_timeline = any(o.get("Type") == "LGATimeline" for o in objs.values())
    if not has_timeline:
        for o in objs.values():
            for key in ("Template", "Super"):
                ref = o.get(key)
                if isinstance(ref, dict):
                    op = ref.get("ObjectPath", "")
                    if op and not op.startswith("/Script/"):
                        parent_key = op.split(".")[0].rsplit("/", 1)[-1]
                        parent_objs = load_ga_objs_recursive(parent_key, visited)
                        if parent_objs:
                            return parent_objs
    return objs


def extract_pbz_profile(ga_key: str, raw_len: float, default_rate: float = 1.35):
    objs = load_ga_objs_recursive(ga_key)
    phase_props = {}
    actions = []
    rate_vals = []
    for o in objs.values():
        if o.get("Type") == "GAAction_ActionPhase_C":
            phase_props = o.get("Properties", {})
        elif o.get("Type") == "LGATimeline" and o.get("Name") == "Main":
            props = o.get("Properties", {})
            for c in props.get("FloatCurves", []):
                if c.get("CurveName") == "Rate":
                    rate_vals = [
                        float(k.get("Value", 1.0))
                        for k in c.get("FloatCurve", {}).get("Keys", [])
                        if float(k.get("Value", 1.0)) > 0.2
                    ]
            for ev in props.get("Actions", []):
                st = float(ev.get("StartTime", 0.0))
                dur = float(ev.get("duration", ev.get("Duration", 0.0)))
                ref = ev.get("Action", {}).get("ObjectPath", "")
                aid = int(ref.rsplit(".", 1)[1]) if "." in ref and ref.rsplit(".", 1)[1].isdigit() else -1
                atype = objs.get(aid, {}).get("Type", "")
                actions.append({"type": atype, "start": st, "end": st + dur})

    avg_rate = sum(rate_vals) / len(rate_vals) if rate_vals else default_rate
    eff_rate = round(max(1.15, min(1.55, avg_rate)), 2)

    hits = sorted([(a["start"], max(a["end"], a["start"] + 0.08)) for a in actions if "DurationBulletWithDeflect" in a["type"] or "Bullet" in a["type"]])
    warps = sorted([(a["start"], max(a["end"], a["start"] + 0.12)) for a in actions if "MotionWarping" in a["type"]])
    trails = sorted([(a["start"], max(a["end"], a["start"] + 0.12)) for a in actions if "PBZWeaponTrail" in a["type"]])
    turns = sorted([(a["start"], max(a["end"], a["start"] + 0.15)) for a in actions if "RotationMode" in a["type"]])

    # Filter out obviously out-of-range actions beyond raw_len
    hits = [(s, min(raw_len - 0.04, e)) for s, e in hits if s < raw_len - 0.06]
    warps = [(s, min(raw_len - 0.04, e)) for s, e in warps if s < raw_len - 0.06]
    trails = [(s, min(raw_len - 0.04, e)) for s, e in trails if s < raw_len - 0.06]
    turns = [(s, min(raw_len - 0.04, e)) for s, e in turns if s < raw_len - 0.06]

    if not hits:
        hits = [(raw_len * 0.22, raw_len * 0.36)]
    if not warps:
        warps = [(max(0.04, hits[0][0] - 0.16), hits[0][0] + 0.04)]
    if not trails:
        trails = [(max(0.05, hits[0][0] - 0.06), hits[-1][1] + 0.05)]
    if not turns:
        turns = [(0.05, max(0.25, hits[0][0]))]

    last_hit_end = hits[-1][1]
    start_dur = float(phase_props.get("StartDuration", 0.15))
    act_dur = float(phase_props.get("ActDuration", max(0.55, last_hit_end - start_dur + 0.08)))
    combo_dur = float(phase_props.get("ComboDuration", 0.42))
    max_snap = float(phase_props.get("MaxSnapDistance", 380.0))

    # Ensure combo window is always safely inside clip length even on long animations
    combo_src_start = min(raw_len * 0.72, max(start_dur + act_dur, last_hit_end + 0.06))
    combo_src_end = min(raw_len - 0.05, combo_src_start + max(combo_dur, 0.42))
    return {
        "rate": eff_rate,
        "start_dur": start_dur,
        "combo_src_start": combo_src_start,
        "combo_src_end": combo_src_end,
        "max_snap": max_snap,
        "hits": hits,
        "warps": warps,
        "trails": trails,
        "turns": turns,
    }


def make_static_glb(src_glb: Path) -> Path:
    """Strip glTF skins/joints/weights from a SkeletalMesh weapon GLB so UE 5.8 Interchange
    imports it directly as a crisp UStaticMesh with exact PBZ geometry, normals, tangents, and UVs."""
    dst_glb = src_glb.with_name(src_glb.stem + "_SM.glb")
    raw = src_glb.read_bytes()
    magic, version, total_len = struct.unpack_from("<4sII", raw, 0)
    assert magic == b"glTF", f"Not a valid GLB: {src_glb}"
    jlen, jtype = struct.unpack_from("<II", raw, 12)
    assert jtype == 0x4E4F534A, "Missing JSON chunk in GLB"
    doc = json.loads(raw[20 : 20 + jlen].decode("utf-8"))
    bin_off = 20 + jlen
    bin_rest = raw[bin_off:]

    doc.pop("skins", None)
    mesh_node_indices = []
    for idx, node in enumerate(doc.get("nodes", [])):
        node.pop("skin", None)
        if "mesh" in node:
            node.pop("children", None)
            mesh_node_indices.append(idx)
    if mesh_node_indices and doc.get("scenes"):
        doc["scenes"][0]["nodes"] = mesh_node_indices
    for mesh in doc.get("meshes", []):
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            for k in list(attrs.keys()):
                if k.startswith("JOINTS_") or k.startswith("WEIGHTS_"):
                    del attrs[k]

    jbytes = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    pad = (4 - (len(jbytes) % 4)) % 4
    jbytes += b" " * pad
    new_total = 12 + 8 + len(jbytes) + len(bin_rest)
    out = struct.pack("<4sIIII", b"glTF", version, new_total, len(jbytes), 0x4E4F534A) + jbytes + bin_rest
    dst_glb.write_bytes(out)
    return dst_glb


def import_weapon_mesh_and_material(weapon_key: str, mesh_info: dict, suffix: str = "", emissive_boost: tuple = None):
    """Import GLB StaticMesh + PBR textures (BC/N/ARM) into /Game/Combat/Weapons/<WeaponKey>/."""
    dst_dir = f"/Game/Combat/Weapons/{weapon_key}"
    lib.make_directory(dst_dir)

    sm_name = f"SM_{weapon_key}{suffix}"
    target_sm_path = f"{dst_dir}/{sm_name}"
    sword_sm = None

    if lib.does_asset_exist(target_sm_path):
        cand = lib.load_asset(target_sm_path)
        if isinstance(cand, u.StaticMesh):
            sword_sm = cand

    if not sword_sm:
        glb_path = Path(mesh_info["glb"])
        assert glb_path.exists(), f"Missing GLB: {glb_path}"
        static_glb = make_static_glb(glb_path)
        import_sub = f"{dst_dir}/ImportSM{suffix}"
        if lib.does_directory_exist(import_sub):
            lib.delete_directory(import_sub)
        lib.make_directory(import_sub)
        task = u.AssetImportTask()
        task.filename = str(static_glb)
        task.destination_path = import_sub
        task.destination_name = sm_name
        task.automated = True
        task.replace_existing = True
        task.save = True
        tools.import_asset_tasks([task])
        existing_sms = [a for p in lib.list_assets(import_sub) if isinstance(a := lib.load_asset(p), u.StaticMesh)]
        assert existing_sms, f"GLB import produced no StaticMesh from {static_glb}"
        imported_sm = existing_sms[0]
        if imported_sm.get_path_name().split(".")[0] != target_sm_path:
            if lib.does_asset_exist(target_sm_path):
                lib.delete_asset(target_sm_path)
            lib.duplicate_asset(imported_sm.get_path_name().split(".")[0], target_sm_path)
        sword_sm = lib.load_asset(target_sm_path)
        assert isinstance(sword_sm, u.StaticMesh), f"Canonical StaticMesh missing at {target_sm_path}"
        # Clean up any leftover skeletal Import folder
        if lib.does_directory_exist(f"{dst_dir}/Import{suffix}"):
            lib.delete_directory(f"{dst_dir}/Import{suffix}")

    # Import PBR textures from Reference/PBZ_Models/<WeaponKey><suffix>/Textures/
    tex_dir = Path(mesh_info["glb"]).parent / "Textures"
    tex_bc = tex_n = tex_arm = None

    def import_tex(src_png: Path, asset_name: str):
        ap = f"{dst_dir}/{asset_name}"
        if lib.does_asset_exist(ap):
            return lib.load_asset(ap)
        if not src_png or not src_png.exists():
            return None
        t = u.AssetImportTask()
        t.filename = str(src_png)
        t.destination_path = dst_dir
        t.destination_name = asset_name
        t.automated = True
        t.replace_existing = True
        t.save = True
        tools.import_asset_tasks([t])
        return lib.load_asset(ap)

    if tex_dir.is_dir():
        pngs = sorted(tex_dir.glob("*.png"))
        for p in pngs:
            nm = p.stem.upper()
            if nm.endswith("_BC") or nm.endswith("_D") or nm.endswith("_BASECOLOR"):
                tex_bc = import_tex(p, f"T_{weapon_key}{suffix}_BC")
            elif nm.endswith("_N") or nm.endswith("_NORMAL"):
                tex_n = import_tex(p, f"T_{weapon_key}{suffix}_N")
            elif nm.endswith("_ARM") or nm.endswith("_ORM") or nm.endswith("_RMA"):
                tex_arm = import_tex(p, f"T_{weapon_key}{suffix}_ARM")

    mat_name = f"M_{weapon_key}{suffix}"
    mat_path = f"{dst_dir}/{mat_name}"
    if lib.does_asset_exist(mat_path):
        lib.delete_asset(mat_path)
    sword_mat = tools.create_asset(mat_name, dst_dir, u.Material, u.MaterialFactoryNew())
    mel = u.MaterialEditingLibrary
    s_bc = None
    if tex_bc:
        s_bc = mel.create_material_expression(sword_mat, u.MaterialExpressionTextureSample, -420, -180)
        s_bc.texture = tex_bc
        mel.connect_material_property(s_bc, "RGB", u.MaterialProperty.MP_BASE_COLOR)
    if tex_arm:
        tex_arm.set_editor_property("srgb", False)
        lib.save_loaded_asset(tex_arm, False)
        s_arm = mel.create_material_expression(sword_mat, u.MaterialExpressionTextureSample, -420, 60)
        s_arm.texture = tex_arm
        s_arm.sampler_type = u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
        mel.connect_material_property(s_arm, "R", u.MaterialProperty.MP_AMBIENT_OCCLUSION)
        mel.connect_material_property(s_arm, "G", u.MaterialProperty.MP_ROUGHNESS)
        mel.connect_material_property(s_arm, "B", u.MaterialProperty.MP_METALLIC)
    if tex_n:
        tex_n.set_editor_property("compression_settings", u.TextureCompressionSettings.TC_NORMALMAP)
        tex_n.set_editor_property("srgb", False)
        lib.save_loaded_asset(tex_n, False)
        s_n = mel.create_material_expression(sword_mat, u.MaterialExpressionTextureSample, -420, 320)
        s_n.texture = tex_n
        s_n.sampler_type = u.MaterialSamplerType.SAMPLERTYPE_NORMAL
        mel.connect_material_property(s_n, "RGB", u.MaterialProperty.MP_NORMAL)

    # Subtle authentic crimson molten glow on ChiRen's red blade edge (driven by max(0, R - G) of BaseColor)
    if emissive_boost and s_bc:
        sub = mel.create_material_expression(sword_mat, u.MaterialExpressionSubtract, -180, -320)
        mel.connect_material_expressions(s_bc, "R", sub, "A")
        mel.connect_material_expressions(s_bc, "G", sub, "B")
        cl = mel.create_material_expression(sword_mat, u.MaterialExpressionClamp, -40, -320)
        mel.connect_material_expressions(sub, "", cl, "")
        tint = mel.create_material_expression(sword_mat, u.MaterialExpressionConstant3Vector, -40, -460)
        tint.set_editor_property("constant", u.LinearColor(emissive_boost[0], emissive_boost[1], emissive_boost[2], 1.0))
        mul = mel.create_material_expression(sword_mat, u.MaterialExpressionMultiply, 140, -360)
        mel.connect_material_expressions(cl, "", mul, "A")
        mel.connect_material_expressions(tint, "", mul, "B")
        mel.connect_material_property(mul, "", u.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.recompile_material(sword_mat)
    lib.save_loaded_asset(sword_mat, False)

    num_mats = len(sword_sm.get_editor_property("static_materials"))
    for slot_i in range(num_mats):
        sword_sm.set_material(slot_i, sword_mat)
    lib.save_loaded_asset(sword_sm, False)

    b = sword_sm.get_bounding_box()
    u.log(
        f"WEAPON_SM_OK {weapon_key}{suffix} path={sword_sm.get_path_name()} "
        f"bounds=({b.min.x:.1f}..{b.max.x:.1f}, {b.min.y:.1f}..{b.max.y:.1f}, {b.min.z:.1f}..{b.max.z:.1f})"
    )
    return sword_sm


def tr_row(weapon_key, intent, target_node, req_win=None, req_src=None, blk_src=None, prio=100):
    return {
        "TriggerInputIntentTag": {"TagName": intent} if intent else {},
        "TriggerEventTag": {},
        "TargetComboTag": {
            "TagName": f"CombatCombo.Node.{weapon_key}.{target_node}" if target_node != "Entry" else "CombatCombo.Node.Entry"
        },
        "RequiredWindowTags": {"GameplayTags": [{"TagName": w} for w in (req_win or [])]},
        "RequiredSourceTags": {"GameplayTags": [{"TagName": s} for s in (req_src or [])]},
        "BlockedSourceTags": {"GameplayTags": [{"TagName": b} for b in (blk_src or [])]},
        "TransitionPriority": prio,
    }


def build_combo_tree_rows(weapon_key: str, available_slots: set):
    """Build faithful, weapon-specific complex combo tree rows."""
    CW = ["CombatCombo.Window.Combo"]
    T = lambda intent, target, rw=None, rs=None, bs=None, p=100: tr_row(weapon_key, intent, target, rw, rs, bs, p)

    if weapon_key == "ChiRen":
        return [
            ("Entry", "CombatCombo.Node.Entry", "", (0, 340), [
                T("CombatInput.Intent.Light", "AirAttackA", [], ["Combat.State.InAir"], ["Combat.State.AirAttackUsed"], 200),
                T("CombatInput.Intent.LightHeavy", "UniqueSkill01", [], [], [], 250),
                T("CombatInput.Intent.SkillE", "Skill01", [], [], [], 180),
                T("CombatInput.Intent.Light", "AttackA", [], [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackB", [], [], [], 100),
            ]),
            # Light spine: A -> AA -> AAA -> AAAA (all 4 branch into double-Heavy!)
            ("Attack_A",     f"CombatCombo.Node.{weapon_key}.AttackA",     f"CombatCombo.Ability.{weapon_key}.AttackA",     (260, 80), [
                T("CombatInput.Intent.Light", "AttackAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackAB", CW, [], [], 110),
                T("CombatInput.Intent.LightHeavy", "UniqueSkill01", CW, [], [], 220),
            ]),
            ("Attack_AA",    f"CombatCombo.Node.{weapon_key}.AttackAA",    f"CombatCombo.Ability.{weapon_key}.AttackAA",    (520, 80), [
                T("CombatInput.Intent.Light", "AttackAAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackAAB", CW, [], [], 110),
                T("CombatInput.Intent.LightHeavy", "UniqueSkill01", CW, [], [], 220),
            ]),
            ("Attack_AAA",   f"CombatCombo.Node.{weapon_key}.AttackAAA",   f"CombatCombo.Ability.{weapon_key}.AttackAAA",   (780, 80), [
                T("CombatInput.Intent.Light", "AttackAAAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackAAAB", CW, [], [], 110),
            ]),
            ("Attack_AAAA",  f"CombatCombo.Node.{weapon_key}.AttackAAAA",  f"CombatCombo.Ability.{weapon_key}.AttackAAAA",  (1040, 80), [
                T("CombatInput.Intent.Heavy", "AttackAAAAB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            # Branch 1: AB -> ABB
            ("Attack_AB",    f"CombatCombo.Node.{weapon_key}.AttackAB",    f"CombatCombo.Ability.{weapon_key}.AttackAB",    (520, 230), [
                T("CombatInput.Intent.Heavy", "AttackABB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Attack_ABB",   f"CombatCombo.Node.{weapon_key}.AttackABB",   f"CombatCombo.Ability.{weapon_key}.AttackABB",   (780, 230), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 90),
            ]),
            # Branch 2: AAB -> AABB
            ("Attack_AAB",   f"CombatCombo.Node.{weapon_key}.AttackAAB",   f"CombatCombo.Ability.{weapon_key}.AttackAAB",   (780, 380), [
                T("CombatInput.Intent.Heavy", "AttackAABB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Attack_AABB",  f"CombatCombo.Node.{weapon_key}.AttackAABB",  f"CombatCombo.Ability.{weapon_key}.AttackAABB",  (1040, 380), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 90),
            ]),
            # Branch 3: AAAB -> AAABB
            ("Attack_AAAB",  f"CombatCombo.Node.{weapon_key}.AttackAAAB",  f"CombatCombo.Ability.{weapon_key}.AttackAAAB",  (1040, 530), [
                T("CombatInput.Intent.Heavy", "AttackAAABB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Attack_AAABB", f"CombatCombo.Node.{weapon_key}.AttackAAABB", f"CombatCombo.Ability.{weapon_key}.AttackAAABB", (1300, 530), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 90),
            ]),
            # Branch 4: AAAAB -> AAAABB
            ("Attack_AAAAB",  f"CombatCombo.Node.{weapon_key}.AttackAAAAB",  f"CombatCombo.Ability.{weapon_key}.AttackAAAAB",  (1300, 230), [
                T("CombatInput.Intent.Heavy", "AttackAAAABB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Attack_AAAABB", f"CombatCombo.Node.{weapon_key}.AttackAAAABB", f"CombatCombo.Ability.{weapon_key}.AttackAAAABB", (1560, 230), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 90),
            ]),
            # Heavy spine: B -> BB -> BBB
            ("Attack_B",     f"CombatCombo.Node.{weapon_key}.AttackB",     f"CombatCombo.Ability.{weapon_key}.AttackB",     (260, 680), [
                T("CombatInput.Intent.Heavy", "AttackBB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Attack_BB",    f"CombatCombo.Node.{weapon_key}.AttackBB",    f"CombatCombo.Ability.{weapon_key}.AttackBB",    (520, 680), [
                T("CombatInput.Intent.Heavy", "AttackBBB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Attack_BBB",   f"CombatCombo.Node.{weapon_key}.AttackBBB",   f"CombatCombo.Ability.{weapon_key}.AttackBBB",   (780, 680), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            # Specials / Dash / Air
            ("Skill_01",       f"CombatCombo.Node.{weapon_key}.Skill01",       f"CombatCombo.Ability.{weapon_key}.Skill01",       (260, 840), [
                T("CombatInput.Intent.Heavy", "DashAttack", CW, [], [], 110),
            ]),
            ("UniqueSkill_01", f"CombatCombo.Node.{weapon_key}.UniqueSkill01", f"CombatCombo.Ability.{weapon_key}.UniqueSkill01", (520, 840), []),
            ("Dash_Attack",    f"CombatCombo.Node.{weapon_key}.DashAttack",    f"CombatCombo.Ability.{weapon_key}.DashAttack",    (780, 840), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 100),
            ]),
            ("AirAttack_A",    f"CombatCombo.Node.{weapon_key}.AirAttackA",    f"CombatCombo.Ability.{weapon_key}.AirAttackA",    (260, -80), []),
            ("Dash_Forward",   f"CombatCombo.Node.{weapon_key}.DashForward",   f"CombatCombo.Ability.{weapon_key}.DashForward",   (1040, 840), [
                T("CombatInput.Intent.Heavy", "DashAttack", CW, [], [], 120),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 100),
            ]),
        ]

    if weapon_key == "BaiYing":
        return [
            ("Entry", "CombatCombo.Node.Entry", "", (0, 320), [
                T("CombatInput.Intent.Light", "AirAttackA", [], ["Combat.State.InAir"], ["Combat.State.AirAttackUsed"], 200),
                T("CombatInput.Intent.Heavy", "AirAttackB", [], ["Combat.State.InAir"], ["Combat.State.AirAttackUsed"], 200),
                T("CombatInput.Intent.LightHeavy", "UniqueSkill01", [], [], [], 250),
                T("CombatInput.Intent.SkillE", "Skill01", [], [], [], 180),
                T("CombatInput.Intent.Light", "AttackA", [], [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackB", [], [], [], 100),
            ]),
            # 5-hit Frost Light spine: A -> AA -> AAA -> AAAA -> AAAAA (each branches into Heavy or SpecialAssault!)
            ("Attack_A",     f"CombatCombo.Node.{weapon_key}.AttackA",     f"CombatCombo.Ability.{weapon_key}.AttackA",     (260, 100), [
                T("CombatInput.Intent.Light", "AttackAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 110),
                T("CombatInput.Intent.LightHeavy", "UniqueSkill01", CW, [], [], 220),
            ]),
            ("Attack_AA",    f"CombatCombo.Node.{weapon_key}.AttackAA",    f"CombatCombo.Ability.{weapon_key}.AttackAA",    (520, 100), [
                T("CombatInput.Intent.Light", "AttackAAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackBB", CW, [], [], 110),
                T("CombatInput.Intent.LightHeavy", "UniqueSkill01", CW, [], [], 220),
            ]),
            ("Attack_AAA",   f"CombatCombo.Node.{weapon_key}.AttackAAA",   f"CombatCombo.Ability.{weapon_key}.AttackAAA",   (780, 100), [
                T("CombatInput.Intent.Light", "AttackAAAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackBBB", CW, [], [], 110),
                T("CombatInput.Intent.SkillE", "SpecialAssault", CW, [], [], 180),
            ]),
            ("Attack_AAAA",  f"CombatCombo.Node.{weapon_key}.AttackAAAA",  f"CombatCombo.Ability.{weapon_key}.AttackAAAA",  (1040, 100), [
                T("CombatInput.Intent.Light", "AttackAAAAA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "SpecialAssault", CW, [], [], 120),
            ]),
            ("Attack_AAAAA", f"CombatCombo.Node.{weapon_key}.AttackAAAAA", f"CombatCombo.Ability.{weapon_key}.AttackAAAAA", (1300, 100), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 90),
            ]),
            # 3-hit Frost Heavy spine: B -> BB -> BBB -> SpecialAssault
            ("Attack_B",     f"CombatCombo.Node.{weapon_key}.AttackB",     f"CombatCombo.Ability.{weapon_key}.AttackB",     (260, 440), [
                T("CombatInput.Intent.Heavy", "AttackBB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackAA", CW, [], [], 95),
            ]),
            ("Attack_BB",    f"CombatCombo.Node.{weapon_key}.AttackBB",    f"CombatCombo.Ability.{weapon_key}.AttackBB",    (520, 440), [
                T("CombatInput.Intent.Heavy", "AttackBBB", CW, [], [], 110),
                T("CombatInput.Intent.Light", "AttackAAA", CW, [], [], 95),
            ]),
            ("Attack_BBB",   f"CombatCombo.Node.{weapon_key}.AttackBBB",   f"CombatCombo.Ability.{weapon_key}.AttackBBB",   (780, 440), [
                T("CombatInput.Intent.Heavy", "SpecialAssault", CW, [], [], 120),
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            # Frost Specials / Assault / Dash / Air A & B
            ("Skill_01",       f"CombatCombo.Node.{weapon_key}.Skill01",       f"CombatCombo.Ability.{weapon_key}.Skill01",       (260, 620), [
                T("CombatInput.Intent.Heavy", "SpecialAssault", CW, [], [], 120),
            ]),
            ("UniqueSkill_01", f"CombatCombo.Node.{weapon_key}.UniqueSkill01", f"CombatCombo.Ability.{weapon_key}.UniqueSkill01", (520, 620), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 100),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 100),
            ]),
            ("Special_Assault",f"CombatCombo.Node.{weapon_key}.SpecialAssault",f"CombatCombo.Ability.{weapon_key}.SpecialAssault",(1040, 440), [
                T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90),
            ]),
            ("Dash_Attack",    f"CombatCombo.Node.{weapon_key}.DashAttack",    f"CombatCombo.Ability.{weapon_key}.DashAttack",    (780, 620), [
                T("CombatInput.Intent.Light", "AttackAA", CW, [], [], 100),
            ]),
            ("AirAttack_A",    f"CombatCombo.Node.{weapon_key}.AirAttackA",    f"CombatCombo.Ability.{weapon_key}.AirAttackA",    (260, -80), []),
            ("AirAttack_B",    f"CombatCombo.Node.{weapon_key}.AirAttackB",    f"CombatCombo.Ability.{weapon_key}.AirAttackB",    (520, -80), []),
            ("Dash_Forward",   f"CombatCombo.Node.{weapon_key}.DashForward",   f"CombatCombo.Ability.{weapon_key}.DashForward",   (1040, 620), [
                T("CombatInput.Intent.Light", "DashAttack", CW, [], [], 120),
                T("CombatInput.Intent.Heavy", "AttackB", CW, [], [], 100),
            ]),
        ]

    # Generic fallback tree for any additional PBZ weapon (Wave 3+!)
    rows = []
    entry_trs = []
    if "AirAttackA" in available_slots:
        entry_trs.append(T("CombatInput.Intent.Light", "AirAttackA", [], ["Combat.State.InAir"], ["Combat.State.AirAttackUsed"], 200))
    if "AirAttackB" in available_slots:
        entry_trs.append(T("CombatInput.Intent.Heavy", "AirAttackB", [], ["Combat.State.InAir"], ["Combat.State.AirAttackUsed"], 200))
    if "UniqueSkill01" in available_slots:
        entry_trs.append(T("CombatInput.Intent.LightHeavy", "UniqueSkill01", [], [], [], 250))
    if "Skill01" in available_slots:
        entry_trs.append(T("CombatInput.Intent.SkillE", "Skill01", [], [], [], 180))
    if "AttackA" in available_slots:
        entry_trs.append(T("CombatInput.Intent.Light", "AttackA", [], [], [], 100))
    if "AttackB" in available_slots:
        entry_trs.append(T("CombatInput.Intent.Heavy", "AttackB", [], [], [], 100))
    rows.append(("Entry", "CombatCombo.Node.Entry", "", (0, 320), entry_trs))

    light_chain = [s for s in ("AttackA", "AttackAA", "AttackAAA", "AttackAAAA", "AttackAAAAA") if s in available_slots]
    heavy_chain = [s for s in ("AttackB", "AttackBB", "AttackBBB", "AttackBBBB") if s in available_slots]
    for idx, s in enumerate(light_chain):
        trs = []
        if idx + 1 < len(light_chain):
            trs.append(T("CombatInput.Intent.Light", light_chain[idx + 1], CW, [], [], 100))
        else:
            trs.append(T("CombatInput.Intent.Light", light_chain[0], CW, [], [], 90))
        h_branch = s + "B"
        if h_branch in available_slots:
            trs.append(T("CombatInput.Intent.Heavy", h_branch, CW, [], [], 110))
        elif heavy_chain:
            trs.append(T("CombatInput.Intent.Heavy", heavy_chain[min(idx, len(heavy_chain) - 1)], CW, [], [], 110))
        if idx <= 1 and "UniqueSkill01" in available_slots:
            trs.append(T("CombatInput.Intent.LightHeavy", "UniqueSkill01", CW, [], [], 220))
        rows.append((s.replace("Attack", "Attack_"), f"CombatCombo.Node.{weapon_key}.{s}", f"CombatCombo.Ability.{weapon_key}.{s}", (260 * (idx + 1), 100), trs))

    # Branch nodes like AB, ABB, AAB, AABB, AAAB, AAABB, AAAAB, AAAABB
    branch_y = 260
    for base_l in ("AttackAB", "AttackAAB", "AttackAAAB", "AttackAAAAB"):
        if base_l in available_slots:
            b2 = base_l + "B"
            trs1 = []
            if b2 in available_slots:
                trs1.append(T("CombatInput.Intent.Heavy", b2, CW, [], [], 110))
            trs1.append(T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90))
            rows.append((base_l.replace("Attack", "Attack_"), f"CombatCombo.Node.{weapon_key}.{base_l}", f"CombatCombo.Ability.{weapon_key}.{base_l}", (600, branch_y), trs1))
            if b2 in available_slots:
                trs2 = [T("CombatInput.Intent.Light", "AttackA", CW, [], [], 90)]
                if heavy_chain:
                    trs2.append(T("CombatInput.Intent.Heavy", heavy_chain[0], CW, [], [], 90))
                rows.append((b2.replace("Attack", "Attack_"), f"CombatCombo.Node.{weapon_key}.{b2}", f"CombatCombo.Ability.{weapon_key}.{b2}", (860, branch_y), trs2))
            branch_y += 150

    for idx, s in enumerate(heavy_chain):
        trs = []
        if idx + 1 < len(heavy_chain):
            trs.append(T("CombatInput.Intent.Heavy", heavy_chain[idx + 1], CW, [], [], 110))
        if light_chain:
            trs.append(T("CombatInput.Intent.Light", light_chain[0], CW, [], [], 90))
        rows.append((s.replace("Attack", "Attack_"), f"CombatCombo.Node.{weapon_key}.{s}", f"CombatCombo.Ability.{weapon_key}.{s}", (260 * (idx + 1), branch_y + 40), trs))

    spec_y = branch_y + 200
    for idx, s in enumerate(("Skill01", "UniqueSkill01", "SpecialAssault", "DashAttack", "DashForward")):
        if s in available_slots:
            trs = [T("CombatInput.Intent.Light", "AttackA", CW, [], [], 95)] if s in ("DashAttack", "DashForward") and "AttackA" in available_slots else []
            rows.append((s, f"CombatCombo.Node.{weapon_key}.{s}", f"CombatCombo.Ability.{weapon_key}.{s}", (260 * (idx + 1), spec_y), trs))
    for idx, s in enumerate(("AirAttackA", "AirAttackB")):
        if s in available_slots:
            rows.append((s, f"CombatCombo.Node.{weapon_key}.{s}", f"CombatCombo.Ability.{weapon_key}.{s}", (260 * (idx + 1), -80), []))
    return rows


def build_weapon_suite(weapon_key: str):
    spec_path = project / f"Reference/PBZ_Combat/Weapons/{weapon_key}_spec.json"
    assert spec_path.exists(), f"Missing weapon spec: {spec_path}"
    spec = json.loads(spec_path.read_text(encoding="utf-8"))
    u.log(f"\n================ BUILDING WEAPON SUITE: {weapon_key} ({spec['display_name']}) ================")

    # 1. Import weapon mesh(es) & PBR material
    emissive_r = (1.65, 0.24, 0.04) if weapon_key == "ChiRen" else ((0.18, 0.72, 0.95) if weapon_key == "BaiShanFengLeiJian" else None)
    emissive_l = (0.45, 0.32, 1.45) if weapon_key == "BaiShanFengLeiJian" else None
    sm_r = import_weapon_mesh_and_material(weapon_key, spec["mesh_r"], suffix=("_R" if spec.get("mesh_l") else ""), emissive_boost=emissive_r)
    sm_l = import_weapon_mesh_and_material(weapon_key, spec["mesh_l"], suffix="_L", emissive_boost=emissive_l) if spec.get("mesh_l") else None

    # 2. Build CombatAbilityDefinitions
    ability_dir = f"/Game/Combat/Data/Abilities/{weapon_key}"
    lib.make_directory(ability_dir)
    da_factory = u.DataAssetFactory()
    ability_defs = {}

    def damage_profile(slot_name: str):
        if slot_name.startswith("AirAttack"):
            return (24.0, 30.0, "Combat.Event.HeavyHit", "air")
        if slot_name in ("UniqueSkill01", "SpecialAssault"):
            return (46.0, 60.0, "Combat.Event.HeavyHit", "finisher")
        if slot_name == "Skill01":
            return (38.0, 48.0, "Combat.Event.HeavyHit", "finisher")
        if slot_name.endswith("BB") or slot_name in ("AttackAAAAA", "AttackBBBB", "AttackBBB"):
            return (32.0, 42.0, "Combat.Event.HeavyHit", "finisher")
        if slot_name.endswith("B") or slot_name == "DashAttack":
            return (22.0, 30.0, "Combat.Event.HeavyHit", "combo")
        if slot_name == "AttackAAAA":
            return (20.0, 24.0, "Combat.Event.LightHit", "combo")
        if slot_name == "AttackAAA":
            return (17.0, 20.0, "Combat.Event.LightHit", "combo")
        if slot_name == "AttackAA":
            return (15.0, 17.0, "Combat.Event.LightHit", "combo")
        return (13.0, 15.0, "Combat.Event.LightHit", "combo")

    # Build weapon-specific attack slots
    slot_entries = []
    for slot_name, sinfo in spec["slots"].items():
        hp_dmg, pos_dmg, hit_ev, kind = damage_profile(slot_name)
        slot_entries.append((slot_name, sinfo["anim_stem"], sinfo["ga_name"], Path(sinfo["psa"]), hp_dmg, pos_dmg, hit_ev, kind))

    # Add shared mobility/defense/reaction abilities under this weapon's tag namespace
    SHARED_BASICS = [
        ("DashForward",  "Hun_TangBlade_Dash_F",             "", None, 0.0, 0.0, "", "dash"),
        ("Dodge",        "Hun_TangBlade_Dodge_Back",         "", None, 0.0, 0.0, "", "dodge"),
        ("Guard",        "Hun_TangBlade_HoldDeflect_Loop",   "", None, 0.0, 0.0, "", "guard"),
        ("GuardSuccess", "Hun_TangBlade_Deflect_success_RM", "", None, 0.0, 0.0, "", "reaction"),
        ("GuardBreak",   "Hun_TangBlade_HoldDeflect_Fail",   "", None, 0.0, 0.0, "", "reaction"),
        ("HeavyHit",     "Hun_TangBlade_Hit_Heavy_B_D",      "", None, 0.0, 0.0, "", "reaction"),
    ]
    for item in SHARED_BASICS:
        slot_entries.append(item)

    for short_name, stem, ga_key, psa_path, hp_dmg, posture_dmg, hit_ev, kind in slot_entries:
        assert stem in manifest, f"Animation stem '{stem}' missing from retargeted_manifest.json! Run ImportCombatAnims.py first."
        m_info = manifest[stem]
        mtg = lib.load_asset(m_info["montage"])
        assert mtg, f"Missing montage {m_info['montage']}"
        bi = mtg.get_editor_property("blend_in")
        bi.set_editor_property("blend_time", 0.15 if kind in ("combo", "finisher", "air") else 0.10)
        bi.set_editor_property("blend_option", u.AlphaBlendOption.CUBIC)
        mtg.set_editor_property("blend_in", bi)
        bo = mtg.get_editor_property("blend_out")
        bo.set_editor_property("blend_time", 0.20)
        bo.set_editor_property("blend_option", u.AlphaBlendOption.CUBIC)
        mtg.set_editor_property("blend_out", bo)
        lib.save_loaded_asset(mtg, False)

        raw_len = float(m_info["length"])
        da_factory.set_editor_property("data_asset_class", u.CombatAbilityDefinition)
        ab = make_or_replace(f"DA_Ability_{weapon_key}_{short_name}", ability_dir, u.CombatAbilityDefinition, da_factory)
        ab.set_editor_property("ability_tag", tag(f"CombatCombo.Ability.{weapon_key}.{short_name}"))
        ab.set_editor_property("ability_class", u.CombatGameplayAbility)
        ab.set_editor_property("montage", mtg)
        ab.set_editor_property("blocked_owner_tags", tag_container(["State.Traversal.Active"]))

        # Auto-compute crisp arena-contained RootMotionTranslationScale from PSA root displacement
        rm_scale = 1.0
        if kind == "air":
            rm_scale = 0.55
        elif psa_path and psa_path.exists() and kind in ("combo", "finisher"):
            rm_max = measure_psa_rm_max(psa_path)
            if rm_max > 340.0:
                rm_scale = round(max(0.32, min(0.82, 275.0 / rm_max)), 2)
        ab.set_editor_property("root_motion_translation_scale", rm_scale)

        min_space = 168.0 if (kind == "air" or short_name in ("AttackAABB", "AttackAAABB", "AttackAAAABB", "AttackBBB")) else (148.0 if kind == "finisher" else (138.0 if kind == "combo" else 0.0))
        ab.set_editor_property("min_target_spacing", min_space)

        windows = []
        tasks = []

        def add_win(wname, wtag, s, e, col):
            w = u.CombatTimelineWindow()
            w.set_editor_property("window_name", wname)
            w.set_editor_property("window_tag", tag(wtag))
            w.set_editor_property("start_time", round(max(0.0, s), 3))
            w.set_editor_property("end_time", round(max(s + 0.05, e), 3))
            w.set_editor_property("track_color", u.LinearColor(*col, 1.0))
            windows.append(w)

        if kind in ("combo", "finisher", "air"):
            prof = extract_pbz_profile(ga_key, raw_len, default_rate=1.35)
            eff_rate = prof["rate"]
            ab.set_editor_property("play_rate", eff_rate)

            combo_s = prof["combo_src_start"] / eff_rate
            combo_e = max(combo_s + 0.36, prof["combo_src_end"] / eff_rate)
            pre_s = max(0.08, combo_s - 0.28)
            last_hit_e = prof["hits"][-1][1] / eff_rate
            dodge_s = max(0.14, min(combo_s - 0.06, last_hit_e))
            move_s = combo_s + 0.20
            eff_dur = min(raw_len / eff_rate, max(move_s + 0.36, combo_e + 0.22))
            combo_e = min(eff_dur, combo_e)
            ab.set_editor_property("duration_override", round(eff_dur, 3))

            if kind == "air":
                ab.set_editor_property("activation_owned_tags", tag_container(["Combat.State.AirAttackUsed"]))
                t_hang = u.new_object(u.CombatTask_GravityScale, outer=ab)
                t_hang.set_editor_property("task_name", "空中收势降落 (Air Control)")
                t_hang.set_editor_property("start_time", 0.0)
                t_hang.set_editor_property("end_time", round(0.35 / eff_rate, 3))
                t_hang.set_editor_property("gravity_scale", 1.8)
                t_hang.set_editor_property("clear_upward_velocity_on_begin", True)
                tasks.append(t_hang)

                t_slam = u.new_object(u.CombatTask_GravityScale, outer=ab)
                t_slam.set_editor_property("task_name", "5x 急速下劈 (GAA_GravityModify)")
                t_slam.set_editor_property("start_time", round(0.36 / eff_rate, 3))
                t_slam.set_editor_property("end_time", round(0.64 / eff_rate, 3))
                t_slam.set_editor_property("gravity_scale", 5.0)
                t_slam.set_editor_property("clear_upward_velocity_on_begin", True)
                t_slam.set_editor_property("vertical_velocity_offset", -240.0)
                tasks.append(t_slam)

            t0s, t0e = prof["turns"][0][0] / eff_rate, prof["turns"][0][1] / eff_rate
            add_win("AttackTurn Window", "CombatCombo.Window.AttackTurn", t0s, min(eff_dur, max(t0s + 0.15, t0e)), (0.92, 0.80, 0.26))
            add_win("Preinput Window", "CombatCombo.Window.Preinput", pre_s, combo_s, (0.42, 0.68, 0.92))
            add_win("Combo Window", "CombatCombo.Window.Combo", combo_s, combo_e, (0.24, 0.80, 0.56))
            if kind == "finisher":
                first_hs = prof["hits"][0][0] / eff_rate
                add_win("HyperArmor Window", "CombatCombo.Window.HyperArmor", max(0.05, first_hs - 0.08), min(eff_dur, last_hit_e + 0.05), (0.95, 0.52, 0.22))
            add_win("DodgeCancel Window", "CombatCombo.Window.DodgeCancel", dodge_s, eff_dur, (0.64, 0.46, 0.88))
            add_win("MovingCancel Window", "CombatCombo.Window.MovingCancel", move_s, eff_dur, (0.36, 0.78, 0.94))

            for wi, (ws_src, we_src) in enumerate(prof["warps"]):
                ws, we = ws_src / eff_rate, we_src / eff_rate
                if ws >= eff_dur - 0.05:
                    continue
                t_warp = u.new_object(u.CombatTask_MotionWarp, outer=ab)
                t_warp.set_editor_property("task_name", f"攻击吸附 #{wi + 1}")
                t_warp.set_editor_property("start_time", round(max(0.02, ws), 3))
                t_warp.set_editor_property("end_time", round(min(eff_dur, max(ws + 0.10, we)), 3))
                t_warp.set_editor_property("search_radius", max(440.0, prof["max_snap"]))
                t_warp.set_editor_property("desired_stop_distance", 162.0)
                t_warp.set_editor_property("max_warp_translation", min(320.0, prof["max_snap"] * 0.7))
                tasks.append(t_warp)

            num_hits = max(1, len(prof["hits"]))
            per_hp = round(max(4.0, hp_dmg / num_hits), 1)
            per_posture = round(max(5.0, posture_dmg / num_hits), 1)
            for hi, (hs_src, he_src) in enumerate(prof["hits"]):
                hs, he = hs_src / eff_rate, he_src / eff_rate
                if hs >= eff_dur - 0.04:
                    continue
                t_hit = u.new_object(u.CombatTask_MeleeHitbox, outer=ab)
                t_hit.set_editor_property("task_name", f"近战判定 #{hi + 1}")
                t_hit.set_editor_property("start_time", round(hs, 3))
                t_hit.set_editor_property("end_time", round(min(eff_dur, max(hs + 0.08, he)), 3))
                t_hit.set_editor_property("hit_radius", 58.0)
                t_hit.set_editor_property("forward_offset", 45.0)
                t_hit.set_editor_property("reach_length", 185.0)
                t_hit.set_editor_property("health_damage", per_hp)
                t_hit.set_editor_property("posture_damage", per_posture)
                t_hit.set_editor_property("parry_reflect_posture_damage", 35.0)
                ev_name = hit_ev if (hi == num_hits - 1) else "Combat.Event.LightHit"
                if ev_name:
                    t_hit.set_editor_property("hit_event_tag", tag(ev_name))
                tasks.append(t_hit)

            if kind == "finisher" or posture_dmg >= 28.0:
                last_hs = prof["hits"][-1][0] / eff_rate
                t_stop = u.new_object(u.CombatTask_HitStop, outer=ab)
                t_stop.set_editor_property("task_name", "命中顿帧 (HitStop)")
                t_stop.set_editor_property("start_time", round(last_hs + 0.02, 3))
                t_stop.set_editor_property("end_time", round(min(eff_dur, last_hs + 0.08), 3))
                t_stop.set_editor_property("time_dilation", 0.18)
                t_stop.set_editor_property("only_when_hit_confirmed", True)
                tasks.append(t_stop)

            if niagara_trail:
                for ti, (ts_src, te_src) in enumerate(prof["trails"][:2]):
                    ts, te = ts_src / eff_rate, te_src / eff_rate
                    if ts >= eff_dur - 0.05:
                        continue
                    t_vfx = u.new_object(u.CombatTask_NiagaraVFX, outer=ab)
                    t_vfx.set_editor_property("task_name", f"武器拖尾 #{ti + 1}")
                    t_vfx.set_editor_property("niagara_system", niagara_trail)
                    t_vfx.set_editor_property("attach_socket", "hand_r")
                    t_vfx.set_editor_property("location_offset", u.Vector(0.0, 0.0, 0.0))
                    t_vfx.set_editor_property("start_time", round(ts, 3))
                    t_vfx.set_editor_property("end_time", round(min(eff_dur, max(ts + 0.10, te)), 3))
                    tasks.append(t_vfx)

        elif kind in ("dodge", "dash"):
            rate = 1.25 if kind == "dodge" else 1.20
            ab.set_editor_property("play_rate", rate)
            eff_dur = min(0.70, raw_len / rate)
            ab.set_editor_property("duration_override", round(eff_dur, 3))
            add_win("Combo Window", "CombatCombo.Window.Combo", 0.18, eff_dur, (0.24, 0.80, 0.56))
            add_win("MovingCancel Window", "CombatCombo.Window.MovingCancel", 0.30, eff_dur, (0.36, 0.78, 0.94))
            t_rm = u.new_object(u.CombatTask_RootMotionScale, outer=ab)
            t_rm.set_editor_property("task_name", "闪避位移缩放")
            t_rm.set_editor_property("start_time", 0.0)
            t_rm.set_editor_property("end_time", round(eff_dur * 0.75, 3))
            t_rm.set_editor_property("translation_scale", 1.25)
            tasks.append(t_rm)

        elif kind == "guard":
            ab.set_editor_property("play_rate", 1.0)
            ab.set_editor_property("duration_override", 0.90)
            ab.set_editor_property("activation_owned_tags", tag_container(["Combat.State.Guarding"]))
            add_win("Parry Window", "CombatCombo.Window.Parry", 0.0, 0.24, (0.98, 0.82, 0.22))
            add_win("DodgeCancel Window", "CombatCombo.Window.DodgeCancel", 0.12, 0.90, (0.64, 0.46, 0.88))
            add_win("MovingCancel Window", "CombatCombo.Window.MovingCancel", 0.26, 0.90, (0.36, 0.78, 0.94))

        else:
            rate = 1.35 if short_name == "GuardSuccess" else 1.22
            eff_dur = 0.85 if short_name == "GuardSuccess" else 1.15
            ab.set_editor_property("play_rate", rate)
            ab.set_editor_property("duration_override", eff_dur)
            if short_name == "GuardBreak":
                ab.set_editor_property("activation_owned_tags", tag_container(["Combat.State.GuardBroken"]))
            elif short_name == "HeavyHit":
                ab.set_editor_property("activation_owned_tags", tag_container(["Combat.State.HitStun"]))
            add_win("MovingCancel Window", "CombatCombo.Window.MovingCancel", eff_dur * 0.72, eff_dur, (0.36, 0.78, 0.94))

        ab.set_editor_property("windows", windows)
        ab.set_editor_property("tasks", tasks)
        res = ab.validate_definition()
        if isinstance(res, tuple):
            ok, err_list = bool(res[0]), list(res[1])
        elif isinstance(res, bool):
            ok, err_list = res, []
        else:
            err_list = list(res)
            ok = (len(err_list) == 0)
        assert ok, f"[{weapon_key}] Ability {short_name} validation failed: {err_list}"
        lib.save_loaded_asset(ab, False)
        ability_defs[short_name] = ab

    # 3. Build DA_AbilityRegistry_<WeaponKey>
    da_factory.set_editor_property("data_asset_class", u.CombatAbilityRegistry)
    registry = make_or_replace(f"DA_AbilityRegistry_{weapon_key}", data_dir, u.CombatAbilityRegistry, da_factory)
    reg_entries = []
    for short_name, ab in ability_defs.items():
        e = u.CombatAbilityRegistryEntry()
        e.set_editor_property("ability_tag", tag(f"CombatCombo.Ability.{weapon_key}.{short_name}"))
        e.set_editor_property("ability_definition", ab)
        reg_entries.append(e)
    registry.set_editor_property("entries", reg_entries)
    lib.save_loaded_asset(registry, False)

    # 4. Build DT_ComboDefinitions_<WeaponKey>
    dt_factory = u.DataTableFactory()
    dt_factory.set_editor_property("struct", u.CombatComboNodeRow.static_struct())
    nodes_dt = make_or_replace(f"DT_ComboDefinitions_{weapon_key}", data_dir, u.DataTable, dt_factory)
    node_rows = build_combo_tree_rows(weapon_key, set(ability_defs.keys()))
    json_rows = []
    for row_name, ctag, atag, pos, transitions in node_rows:
        json_rows.append({
            "Name": row_name,
            "ComboTag": {"TagName": ctag},
            "AbilityTag": {"TagName": atag} if atag else {},
            "GrantedTags": {"GameplayTags": []},
            "Transitions": transitions,
            "EditorPosition": {"X": float(pos[0]), "Y": float(pos[1])},
        })
    assert u.DataTableFunctionLibrary.fill_data_table_from_json_string(nodes_dt, json.dumps(json_rows)), f"Failed filling DT for {weapon_key}"
    lib.save_loaded_asset(nodes_dt, False)

    # 5. Build DA_Combo_<WeaponKey>
    da_factory.set_editor_property("data_asset_class", u.CombatComboConfig)
    combo_cfg = make_or_replace(f"DA_Combo_{weapon_key}", data_dir, u.CombatComboConfig, da_factory)
    combo_cfg.set_editor_property("nodes_table", nodes_dt)
    combo_cfg.set_editor_property("ability_registry", registry)
    combo_cfg.set_editor_property("entry_combo_tag", tag("CombatCombo.Node.Entry"))
    combo_cfg.set_editor_property("preinput_window_tag", tag("CombatCombo.Window.Preinput"))
    combo_cfg.set_editor_property("input_buffer_seconds", 0.45)

    def make_global(disp, kind_enum, ab_short, intent=None, ev=None, can_int=True, int_wins=None, blk=None, prio=200):
        g = u.CombatGlobalAbilityEntry()
        g.set_editor_property("display_name", disp)
        g.set_editor_property("kind", kind_enum)
        g.set_editor_property("ability_tag", tag(f"CombatCombo.Ability.{weapon_key}.{ab_short}"))
        if intent:
            g.set_editor_property("trigger_intent_tag", tag(intent))
        if ev:
            g.set_editor_property("trigger_event_tag", tag(ev))
        g.set_editor_property("can_interrupt_combo", can_int)
        if int_wins:
            g.set_editor_property("interrupt_required_window_tags", tag_container(int_wins))
        if blk:
            g.set_editor_property("blocked_owner_tags", tag_container(blk))
        g.set_editor_property("priority", prio)
        return g

    combo_cfg.set_editor_property("global_abilities", [
        make_global("闪避 (Dodge)", u.CombatGlobalAbilityKind.ACTIVE, "Dodge",
                    intent="CombatInput.Intent.Dodge", can_int=True, int_wins=["CombatCombo.Window.DodgeCancel"], prio=200),
        make_global("格挡 (Guard)", u.CombatGlobalAbilityKind.STATE, "Guard",
                    intent="CombatInput.Intent.Guard", can_int=True, int_wins=["CombatCombo.Window.DodgeCancel"], prio=190),
        make_global("完美弹反 (GuardSuccess)", u.CombatGlobalAbilityKind.REACTION, "GuardSuccess",
                    ev="Combat.Event.GuardSuccess", can_int=True, prio=320),
        make_global("破防 (GuardBreak)", u.CombatGlobalAbilityKind.REACTION, "GuardBreak",
                    ev="Combat.Event.GuardBreak", can_int=True, prio=350),
        make_global("重受击 (HeavyHit)", u.CombatGlobalAbilityKind.REACTION, "HeavyHit",
                    ev="Combat.Event.HeavyHit", can_int=True, blk=["Combat.State.HyperArmor", "CombatCombo.Window.HyperArmor"], prio=300),
    ])

    val_res = combo_cfg.validate_combo_config()
    if isinstance(val_res, tuple):
        val_ok, val_errs = bool(val_res[0]), list(val_res[1])
    elif isinstance(val_res, bool):
        val_ok, val_errs = val_res, []
    else:
        val_errs = list(val_res)
        val_ok = (len(val_errs) == 0)
    assert val_ok, f"DA_Combo_{weapon_key} validation failed: {val_errs}"
    lib.save_loaded_asset(combo_cfg, False)

    # 6. Build DA_Weapon_<WeaponKey>
    da_factory.set_editor_property("data_asset_class", u.CombatWeaponDefinition)
    wdef = make_or_replace(f"DA_Weapon_{weapon_key}", weapons_data_dir, u.CombatWeaponDefinition, da_factory)
    wdef.set_editor_property("weapon_tag", tag(f"Combat.Weapon.{weapon_key}"))
    wdef.set_editor_property("display_name", spec["display_name"])
    wdef.set_editor_property("combo_config", combo_cfg)
    wdef.set_editor_property("right_hand_mesh", sm_r)
    if sm_l:
        wdef.set_editor_property("left_hand_mesh", sm_l)

    # Extract authentic frame-0 idle grip from AttackA (right + left hands so idle -> AttackA has zero pop!)
    aud_a = spec["slots"].get("AttackA", {}).get("audit", {})
    f0 = aud_a.get("f0_wr")
    if f0:
        wdef.set_editor_property("right_idle_grip_location", u.Vector(*f0["pos"]))
        q = u.Quat(*f0["quat"])
        q.normalize()
        wdef.set_editor_property("right_idle_grip_rotation", q.rotator())
    f0_l = aud_a.get("f0_wl")
    if sm_l and f0_l:
        wdef.set_editor_property("left_idle_grip_location", u.Vector(*f0_l["pos"]))
        ql = u.Quat(*f0_l["quat"])
        ql.normalize()
        wdef.set_editor_property("left_idle_grip_rotation", ql.rotator())

    zb = spec["mesh_r"].get("bounds", {}).get("z", [-65.0, 160.0])
    wdef.set_editor_property("handle_min_z", min(-20.0, float(zb[0]) - 2.0))
    wdef.set_editor_property("handle_max_z", 12.0)
    col = spec.get("theme_color", [0.92, 0.78, 0.34])
    wdef.set_editor_property("theme_color", u.LinearColor(col[0], col[1], col[2], 1.0))
    apply_carry_defaults(wdef, weapon_key)
    lib.save_loaded_asset(wdef, False)

    u.log(
        f"WEAPON_SUITE_READY key={weapon_key} abilities={len(ability_defs)} "
        f"nodes={len(json_rows)} combo_valid=TRUE wdef={wdef.get_path_name()}"
    )
    return wdef


def ensure_heimoshang_weapon_def():
    da_factory = u.DataAssetFactory()
    da_factory.set_editor_property("data_asset_class", u.CombatWeaponDefinition)
    wdef = make_or_replace("DA_Weapon_HeiMoShang", weapons_data_dir, u.CombatWeaponDefinition, da_factory)
    combo_cfg = lib.load_asset("/Game/Combat/Data/DA_Combo_HeiMoShang")
    sword_sm = lib.load_asset("/Game/Combat/Weapons/HeiMoShang/Hun_HeiMoShang_SM/StaticMeshes/SM_HeiMoShang")
    assert combo_cfg and sword_sm, "Missing DA_Combo_HeiMoShang or SM_HeiMoShang"
    wdef.set_editor_property("weapon_tag", tag("Combat.Weapon.HeiMoShang"))
    wdef.set_editor_property("display_name", "黑魔伤")
    wdef.set_editor_property("combo_config", combo_cfg)
    wdef.set_editor_property("right_hand_mesh", sword_sm)
    wdef.set_editor_property("right_idle_grip_location", u.Vector(-8.6591, 3.4260, 1.4383))
    q = u.Quat(-0.258855, -0.352326, 0.578309, 0.688781)
    q.normalize()
    wdef.set_editor_property("right_idle_grip_rotation", q.rotator())
    wdef.set_editor_property("handle_min_z", -42.0)
    wdef.set_editor_property("handle_max_z", 12.0)
    wdef.set_editor_property("theme_color", u.LinearColor(0.86, 0.68, 0.98, 1.0))
    apply_carry_defaults(wdef, "HeiMoShang")
    lib.save_loaded_asset(wdef, False)
    return wdef


# Build requested weapons + wire ordered WeaponLoadout onto BP_PBZPlayerCharacter
targets_env = os.environ.get("PBZ_BUILD_WEAPONS", "ChiRen,BaiYing")
target_keys = [k.strip() for k in targets_env.split(",") if k.strip()]

w_hms = ensure_heimoshang_weapon_def()
built_map = {"HeiMoShang": w_hms}
for wk in target_keys:
    built_map[wk] = build_weapon_suite(wk)

# Gather full ordered loadout (preserving any previously built Wave 3+ weapons too!)
PREFERRED_ORDER = ["HeiMoShang", "ChiRen", "BaiYing", "BaiShanFengLeiJian", "JueYing", "ChiZheCanJian", "ZhanMaBlade"]
loadout = []
for wk in PREFERRED_ORDER:
    if wk in built_map:
        loadout.append(built_map[wk])
    else:
        p = f"{weapons_data_dir}/DA_Weapon_{wk}"
        if lib.does_asset_exist(p):
            w = lib.load_asset(p)
            if isinstance(w, u.CombatWeaponDefinition):
                loadout.append(w)

player_bp = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
assert player_bp, "Missing BP_PBZPlayerCharacter"
player_cdo = u.get_default_object(player_bp.generated_class())
player_cdo.set_editor_property("weapon_loadout", loadout)
player_cdo.set_editor_property("current_weapon_index", 0)
u.BlueprintEditorLibrary.compile_blueprint(player_bp)
assert lib.save_loaded_asset(player_bp, False)
u.log(f"MULTI_WEAPON_LOADOUT_WIRED count={len(loadout)} weapons={[w.get_name() for w in loadout]}")
