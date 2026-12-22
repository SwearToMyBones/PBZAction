"""UE 5.8 Editor commandlet: Batch-import PBZ combat .psa animations (incremental by default),
retarget onto Manny via RTG_HunToManny, enable root motion, bake physical handle-segment
3-anchor weapon_r curves (plus optional dual-wield weapon_l Weapon2_* curves), and create
smooth Cubic-blended DefaultSlot AnimMontages."""

import json
import math
import os
import struct
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
psa_dir = project / "Reference/PBZ_Combat/Anim"
stage = project / "Saved/HunImport"
rig_folder = "/Game/PlumPole/Retarget/Hun"
src_folder = "/Game/Combat/Source"
dst_folder = "/Game/Combat/Animations"
mtg_folder = "/Game/Combat/Montages"

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
for folder in (src_folder, dst_folder, mtg_folder):
    lib.make_directory(folder)


def assets_of(folder, cls):
    return [a for p in lib.list_assets(folder) if isinstance(a := lib.load_asset(p), cls)]


meshes = assets_of(rig_folder, u.SkeletalMesh)
assert len(meshes) == 1, f"Expected SK_HunPole in {rig_folder}, got {meshes}"
source_mesh = meshes[0]
target_mesh = lib.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")
rt = lib.load_asset("/Game/PlumPole/Retarget/RTG_HunToManny")
assert target_mesh and rt, "Missing SKM_Manny_Simple or RTG_HunToManny"

sel_bones = json.loads((stage / "bones.json").read_text(encoding="utf-8"))
IN_PLACE_STEMS = {"Hun_TangBlade_HoldDeflect_Loop"}

# Optional env vars:
#   PBZ_FORCE_RETARGET=1 -> rebuild all existing clips
#   PBZ_RETARGET_FILTER=ChiRen,BaiYing -> only rebuild clips whose stem contains any comma-separated substring
FORCE_RETARGET = os.environ.get("PBZ_FORCE_RETARGET", "0") == "1"
FILTER_TOKENS = [t.strip() for t in os.environ.get("PBZ_RETARGET_FILTER", "").split(",") if t.strip()]


def extract_psa_weapon_anchors(path: Path, weapon_bone: str = "weapon_r", handle_min_z: float = -76.0, handle_max_z: float = 12.0):
    """Extract per-frame weapon_r (or weapon_l) relative transforms in Hun's hand_r, hand_l, AND pelvis spaces
    directly from the original PBZ .psa skeleton hierarchy, plus auto-classify each frame's owner anchor using
    shortest distance to the physical weapon HANDLE SEGMENT z in [handle_min_z, handle_max_z]:
      - 'R' (hand_r) when hand_r is gripping the handle (handle_d_hr <= handle_d_hl and <= 20 cm)
      - 'L' (hand_l) when hand_l is gripping the handle (handle_d_hl < handle_d_hr and <= 20 cm)
      - 'P' (pelvis) ONLY on genuine mid-air sword spins/tosses where NEITHER hand touches the handle."""
    raw = path.read_bytes()
    chunks = {}
    offset = 0
    while offset + 32 <= len(raw):
        name, _, size, count = struct.unpack_from("<20siii", raw, offset)
        offset += 32
        chunks[name.rstrip(b"\0")] = (offset, size, count)
        offset += size * count

    begin, size, count = chunks[b"BONENAMES"]
    names, parents = [], []
    for j in range(count):
        rec = raw[begin + j * size : begin + (j + 1) * size]
        names.append(rec[:64].split(b"\0")[0].decode("utf-8", errors="ignore"))
        parents.append(struct.unpack_from("<i", rec, 72)[0])
    nmap = {n.lower(): i for i, n in enumerate(names)}
    if weapon_bone not in nmap or "hand_r" not in nmap or "hand_l" not in nmap or "pelvis" not in nmap:
        return None

    base, stride, total = chunks[b"ANIMKEYS"]
    frames = total // count
    has_scale = b"SCALEKEYS" in chunks and chunks[b"SCALEKEYS"][2] == total
    scale_base, scale_size = (chunks[b"SCALEKEYS"][0], chunks[b"SCALEKEYS"][1]) if has_scale else (0, 0)

    def q_mul(a, b):
        ax, ay, az, aw = a
        bx, by, bz, bw = b
        return (
            aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz,
        )

    def q_conj(q):
        return (-q[0], -q[1], -q[2], q[3])

    def q_rot(q, v):
        r = q_mul(q_mul(q, (v[0], v[1], v[2], 0.0)), q_conj(q))
        return (r[0], r[1], r[2])

    def v_add(a, b):
        return (a[0] + b[0], a[1] + b[1], a[2] + b[2])

    def v_sub(a, b):
        return (a[0] - b[0], a[1] - b[1], a[2] - b[2])

    def v_len(a):
        return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])

    def dist_to_handle(hand_p, wp, wq):
        bz = q_rot(wq, (0.0, 0.0, 1.0))
        rel = v_sub(hand_p, wp)
        t = max(handle_min_z, min(handle_max_z, rel[0] * bz[0] + rel[1] * bz[1] + rel[2] * bz[2]))
        closest = (wp[0] + bz[0] * t, wp[1] + bz[1] * t, wp[2] + bz[2] * t)
        return v_len(v_sub(hand_p, closest))

    def make_rel(child_p, child_q, parent_p, parent_q):
        inv_pq = q_conj(parent_q)
        rp = q_rot(inv_pq, v_sub(child_p, parent_p))
        rq = q_mul(inv_pq, child_q)
        ql = max(1e-8, math.sqrt(sum(c * c for c in rq)))
        rq = tuple(c / ql for c in rq)
        return rp, rq

    def local_xf(j, f):
        x, y, z, qx, qy, qz, qw, _ = struct.unpack_from("<8f", raw, base + (f * count + j) * stride)
        return (x, -y, z), (qx, -qy, qz, -qw if j == 0 else qw)

    def chain_of(j):
        ch = []
        c = j
        while True:
            ch.append(c)
            p = parents[c]
            if p < 0 or p == c:
                break
            c = p
        ch.reverse()
        return ch

    j_w = nmap[weapon_bone]
    ch_w = chain_of(j_w)
    ch_hr = chain_of(nmap["hand_r"])
    ch_hl = chain_of(nmap["hand_l"])
    ch_pel = chain_of(nmap["pelvis"])

    def eval_chain(ch, f):
        wp, wq = (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)
        for idx in ch:
            lp, lq = local_xf(idx, f)
            wp = v_add(wp, q_rot(wq, lp))
            wq = q_mul(wq, lq)
        return wp, wq

    prefer_left = (weapon_bone == "weapon_l")
    records = []
    for f in range(frames):
        pw, qw = eval_chain(ch_w, f)
        phr, qhr = eval_chain(ch_hr, f)
        phl, qhl = eval_chain(ch_hl, f)
        ppel, qpel = eval_chain(ch_pel, f)

        rel_r = make_rel(pw, qw, phr, qhr)
        rel_l = make_rel(pw, qw, phl, qhl)
        rel_p = make_rel(pw, qw, ppel, qpel)

        # Measure distance to physical handle segment (handles long two-handed odachi grip sliding cleanly!)
        hd_r = dist_to_handle(phr, pw, qw)
        hd_l = dist_to_handle(phl, pw, qw)
        if prefer_left:
            if hd_l <= hd_r + 1.5 and hd_l <= 22.0:
                owner = "L"
            elif hd_r <= 22.0:
                owner = "R"
            else:
                owner = "P"
        else:
            if hd_r <= hd_l + 1.5 and hd_r <= 22.0:
                owner = "R"
            elif hd_l <= 22.0:
                owner = "L"
            else:
                owner = "P"

        if has_scale:
            sx, sy, sz, _ = struct.unpack_from("<4f", raw, scale_base + (f * count + j_w) * scale_size)
        else:
            sx, sy, sz = 1.0, 1.0, 1.0
        records.append({
            "owner": owner,
            "r": rel_r,
            "l": rel_l,
            "p": rel_p,
            "scale": (sx, sy, sz),
            "hd_r": hd_r,
            "hd_l": hd_l,
        })
    return records


def resample_records(records, target_keys: int):
    src_n = len(records)
    if src_n == target_keys or target_keys <= 0:
        return records
    return [records[min(src_n - 1, round(i * (src_n - 1) / max(1, target_keys - 1)))] for i in range(target_keys)]


def build_anchor_curves(records, default_q_r, default_q_l, prefix="Weapon", weight_prefix="Weapon"):
    wr_w, wl_w, wp_w = [], [], []
    r_tx, r_ty, r_tz, r_qx, r_qy, r_qz, r_qw = [], [], [], [], [], [], []
    l_tx, l_ty, l_tz, l_qx, l_qy, l_qz, l_qw = [], [], [], [], [], [], []
    p_tx, p_ty, p_tz, p_qx, p_qy, p_qz, p_qw = [], [], [], [], [], [], []

    prev_qr = default_q_r
    prev_ql = default_q_l
    prev_qp = (0.0, 0.0, 0.0, 1.0)
    has_r = any(rec["owner"] == "R" for rec in records)
    has_l = any(rec["owner"] == "L" for rec in records)
    has_p = any(rec["owner"] == "P" for rec in records)
    max_handle_dist = 0.0

    def align_q(q, prev):
        if q[0] * prev[0] + q[1] * prev[1] + q[2] * prev[2] + q[3] * prev[3] < 0.0:
            return (-q[0], -q[1], -q[2], -q[3])
        return q

    for rec in records:
        own = rec["owner"]
        w_r = 1.0 if own == "R" else 0.0
        w_l = 1.0 if own == "L" else 0.0
        w_p = 1.0 if own == "P" else 0.0
        wr_w.append(w_r)
        wl_w.append(w_l)
        wp_w.append(w_p)

        pr, qr = rec["r"]
        pl, ql = rec["l"]
        pp, qp = rec["p"]
        if own == "R":
            max_handle_dist = max(max_handle_dist, rec["hd_r"])
        elif own == "L":
            max_handle_dist = max(max_handle_dist, rec["hd_l"])

        if has_r:
            if w_r > 0.0:
                qr = align_q(qr, prev_qr)
                prev_qr = qr
            r_tx.append(w_r * pr[0]); r_ty.append(w_r * pr[1]); r_tz.append(w_r * pr[2])
            r_qx.append(w_r * qr[0]); r_qy.append(w_r * qr[1]); r_qz.append(w_r * qr[2]); r_qw.append(w_r * qr[3])

        if has_l:
            if w_l > 0.0:
                ql = align_q(ql, prev_ql)
                prev_ql = ql
            l_tx.append(w_l * pl[0]); l_ty.append(w_l * pl[1]); l_tz.append(w_l * pl[2])
            l_qx.append(w_l * ql[0]); l_qy.append(w_l * ql[1]); l_qz.append(w_l * ql[2]); l_qw.append(w_l * ql[3])

        if has_p:
            if w_p > 0.0:
                qp = align_q(qp, prev_qp)
                prev_qp = qp
            p_tx.append(w_p * pp[0]); p_ty.append(w_p * pp[1]); p_tz.append(w_p * pp[2])
            p_qx.append(w_p * qp[0]); p_qy.append(w_p * qp[1]); p_qz.append(w_p * qp[2]); p_qw.append(w_p * qp[3])

    specs = []
    if has_r:
        specs.extend([
            (f"{weight_prefix}_WR", wr_w),
            (f"{prefix}R_TX", r_tx), (f"{prefix}R_TY", r_ty), (f"{prefix}R_TZ", r_tz),
            (f"{prefix}R_QX", r_qx), (f"{prefix}R_QY", r_qy), (f"{prefix}R_QZ", r_qz), (f"{prefix}R_QW", r_qw),
        ])
    if has_l:
        specs.extend([
            (f"{weight_prefix}_WL", wl_w),
            (f"{prefix}L_TX", l_tx), (f"{prefix}L_TY", l_ty), (f"{prefix}L_TZ", l_tz),
            (f"{prefix}L_QX", l_qx), (f"{prefix}L_QY", l_qy), (f"{prefix}L_QZ", l_qz), (f"{prefix}L_QW", l_qw),
        ])
    if has_p:
        specs.extend([
            (f"{weight_prefix}_WP", wp_w),
            (f"{prefix}P_TX", p_tx), (f"{prefix}P_TY", p_ty), (f"{prefix}P_TZ", p_tz),
            (f"{prefix}P_QX", p_qx), (f"{prefix}P_QY", p_qy), (f"{prefix}P_QZ", p_qz), (f"{prefix}P_QW", p_qw),
        ])
    counts = (int(sum(wr_w)), int(sum(wl_w)), int(sum(wp_w)))
    return specs, max_handle_dist, counts


def import_psa(path: Path):
    asset_name = "A_" + path.stem
    asset_path = f"{src_folder}/{asset_name}"
    if lib.does_asset_exist(asset_path):
        existing = lib.load_asset(asset_path)
        if existing and float(existing.get_play_length()) > 0.05:
            return existing
        lib.delete_asset(asset_path)

    raw = path.read_bytes()
    chunks = {}
    offset = 0
    while offset + 32 <= len(raw):
        name, _, size, count = struct.unpack_from("<20siii", raw, offset)
        offset += 32
        chunks[name.rstrip(b"\0")] = (offset, size, count)
        offset += size * count

    begin, size, count = chunks[b"BONENAMES"]
    indices = {}
    for j in range(count):
        bname = raw[begin + j * size : begin + j * size + 64].split(b"\0")[0].decode("utf-8", errors="ignore").lower()
        if bname in sel_bones:
            indices[bname] = j

    base, stride, total = chunks[b"ANIMKEYS"]
    frames = total // count
    assert frames >= 2, f"{path.name}: too few frames ({frames})"

    has_scale = b"SCALEKEYS" in chunks and chunks[b"SCALEKEYS"][2] == total
    if has_scale:
        scale_base, scale_size, _ = chunks[b"SCALEKEYS"]

    export_rate = struct.unpack_from("<f", raw, chunks[b"ANIMINFO"][0] + 152)[0]
    raw_fps = export_rate if export_rate > 1.0 else 30.0
    fps = min((30, 60, 120), key=lambda candidate: abs(candidate - raw_fps))

    factory = u.AnimSequenceFactory()
    factory.target_skeleton = source_mesh.skeleton
    factory.preview_skeletal_mesh = source_mesh
    clip = tools.create_asset(asset_name, src_folder, u.AnimSequence, factory)
    c = clip.controller
    c.open_bracket("Import PBZ Combat PSA", False)
    c.set_frame_rate(u.FrameRate(fps, 1), False)
    c.set_number_of_frames(u.FrameNumber(frames - 1), False)
    for bname, j in indices.items():
        pos, rot, scale = [], [], []
        for frame in range(frames):
            k = frame * count + j
            x, y, z, qx, qy, qz, qw, _ = struct.unpack_from("<8f", raw, base + k * stride)
            if has_scale:
                sx, sy, sz, _ = struct.unpack_from("<4f", raw, scale_base + k * scale_size)
            else:
                sx, sy, sz = 1.0, 1.0, 1.0
            pos.append(u.Vector(x, -y, z))
            rot.append(u.Quat(qx, -qy, qz, -qw if j == 0 else qw))
            scale.append(u.Vector(sx, sy, sz))
        c.add_bone_curve(bname, False)
        c.set_bone_track_keys(bname, pos, rot, scale, False)
    u.PlumPoleMotionProfile.finalize_imported_tracks(clip)
    c.close_bracket(False)
    lib.save_loaded_asset(clip, False)
    return clip


def needs_retarget(stem: str) -> bool:
    if FILTER_TOKENS:
        return any(tok.lower() in stem.lower() for tok in FILTER_TOKENS)
    if FORCE_RETARGET:
        return True
    anim_path = f"{dst_folder}/Manny_A_{stem}"
    mtg_path = f"{mtg_folder}/AM_{stem}"
    return not (lib.does_asset_exist(anim_path) and lib.does_asset_exist(mtg_path))


psa_files = sorted(psa_dir.glob("*.psa"))
assert psa_files, f"No .psa files found in {psa_dir}"
to_process = [p for p in psa_files if needs_retarget(p.stem)]
u.log(f"COMBAT_IMPORT_START total={len(psa_files)} to_process={len(to_process)} force={FORCE_RETARGET} filter={FILTER_TOKENS}")

psa_by_stem = {p.stem: p for p in psa_files}
weapon_tracks_written = 0

if to_process:
    clips = [(p.stem, import_psa(p)) for p in to_process]
    args = u.IKRetargetBatchOperationInputs()
    args.assets_to_retarget = [lib.find_asset_data(c.get_path_name()) for _, c in clips]
    args.source_mesh = source_mesh
    args.target_mesh = target_mesh
    args.ik_retarget_asset = rt
    args.target_path = dst_folder
    args.prefix = "Manny_"
    args.overwrite_existing_files = True
    args.include_referenced_assets = False
    results = u.IKRetargetBatchOperation.run_batch_retarget(args)
    assert len(results) == len(clips), f"Retarget count mismatch: {len(results)} vs {len(clips)}"

    for result in results:
        anim = result.get_asset()
        assert anim.get_editor_property("skeleton") == target_mesh.skeleton
        stem = anim.get_name().replace("Manny_A_", "")
        in_place = stem in IN_PLACE_STEMS
        anim.set_editor_property("enable_root_motion", not in_place)
        anim.set_editor_property("force_root_lock", in_place)

        psa_path = psa_by_stem.get(stem)
        if psa_path:
            records_r = extract_psa_weapon_anchors(psa_path, "weapon_r")
            records_l = extract_psa_weapon_anchors(psa_path, "weapon_l")
            if records_r:
                c = anim.controller
                if hasattr(c, "get_model") and c.get_model():
                    num_keys = int(c.get_model().get_number_of_keys())
                elif hasattr(anim, "get_number_of_sampled_keys"):
                    num_keys = int(anim.get_number_of_sampled_keys())
                else:
                    num_keys = len(records_r)
                records_r = resample_records(records_r, num_keys)
                play_len = float(anim.get_play_length())
                times = [play_len * i / max(1, num_keys - 1) for i in range(num_keys)]

                pos = [u.Vector(*rec["r"][0]) for rec in records_r]
                rot = [u.Quat(*rec["r"][1]) for rec in records_r]
                scale = [u.Vector(*rec["scale"]) for rec in records_r]

                curve_specs, max_hd, (n_r, n_l, n_p) = build_anchor_curves(
                    records_r,
                    default_q_r=(-0.258855, -0.352326, 0.578309, 0.688781),
                    default_q_l=(0.0, 0.0, 0.0, 1.0),
                    prefix="Weapon",
                    weight_prefix="Weapon",
                )
                assert max_hd <= 23.0, f"{stem}: held weapon exceeded 23.0cm handle distance ({max_hd:.1f}cm)!"

                # Optional dual-wield weapon_l track (for DoubleBlade / JueYing / SnakeDual / DualHook!)
                if records_l:
                    records_l = resample_records(records_l, num_keys)
                    l_specs, max_hd_l, _ = build_anchor_curves(
                        records_l,
                        default_q_r=(0.0, 0.0, 0.0, 1.0),
                        default_q_l=(0.0, 0.0, 0.0, 1.0),
                        prefix="Weapon2",
                        weight_prefix="Weapon2",
                    )
                    curve_specs.extend(l_specs)

                c.open_bracket("Transfer PBZ 3-anchor weapon curves", False)
                c.add_bone_curve("weapon_r", False)
                ok = c.set_bone_track_keys("weapon_r", pos, rot, scale, False)
                assert ok, f"Failed writing weapon_r keys ({len(pos)} vs {num_keys}) on {anim.get_name()}"
                for cname, vals in curve_specs:
                    u.PlumPoleMotionProfile.set_float_curve_keys(anim, cname, times, vals)
                u.PlumPoleMotionProfile.finalize_imported_tracks(anim)
                c.close_bracket(False)
                u.log(f"WEAPON_ANCHOR_OK {stem:38s} R={n_r:3d} L={n_l:3d} P={n_p:3d} max_handle_dist={max_hd:.1f}cm")
                weapon_tracks_written += 1

        lib.save_loaded_asset(anim, False)

        mtg_name = "AM_" + stem
        mtg_path = f"{mtg_folder}/{mtg_name}"
        if lib.does_asset_exist(mtg_path):
            lib.delete_asset(mtg_path)
        factory = u.AnimMontageFactory()
        factory.set_editor_property("source_animation", anim)
        mtg = tools.create_asset(mtg_name, mtg_folder, u.AnimMontage, factory)
        assert mtg, f"Failed to create montage for {anim.get_name()}"
        bi = mtg.get_editor_property("blend_in")
        bi.set_editor_property("blend_time", 0.15)
        bi.set_editor_property("blend_option", u.AlphaBlendOption.CUBIC)
        mtg.set_editor_property("blend_in", bi)
        bo = mtg.get_editor_property("blend_out")
        bo.set_editor_property("blend_time", 0.20)
        bo.set_editor_property("blend_option", u.AlphaBlendOption.CUBIC)
        mtg.set_editor_property("blend_out", bo)
        lib.save_loaded_asset(mtg, False)

# Rebuild full manifest across ALL retargeted animations in /Game/Combat/Animations
summary = []
for p in psa_files:
    stem = p.stem
    anim_path = f"{dst_folder}/Manny_A_{stem}"
    mtg_path = f"{mtg_folder}/AM_{stem}"
    if lib.does_asset_exist(anim_path) and lib.does_asset_exist(mtg_path):
        anim = lib.load_asset(anim_path)
        mtg = lib.load_asset(mtg_path)
        summary.append({
            "stem": stem,
            "anim": anim.get_path_name(),
            "montage": mtg.get_path_name(),
            "length": round(float(anim.get_play_length()), 4),
        })

manifest_path = project / "Reference/PBZ_Combat/retargeted_manifest.json"
manifest_path.write_text(json.dumps(summary, indent=2), encoding="utf-8")
u.log(f"COMBAT_RETARGET_OK total_manifest={len(summary)} newly_processed={len(to_process)} weapon_tracks={weapon_tracks_written}")
