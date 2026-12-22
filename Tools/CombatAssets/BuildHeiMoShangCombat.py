"""UE 5.8 Editor script: Build the full 25-ability, 20-node PBZ HeiMoShang complex combo asset suite
using real retargeted Manny Montages and extracted PBZ GA_Hun_HeiMoShang_* frame timings,
wire it onto BP_PBZPlayerCharacter, and place a Manny-skinned ACombatDummyCharacter sparring arena
in /Game/Traversal/Maps/L_TraversalTest."""

import json
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
manifest = {m["stem"]: m for m in json.loads((project / "Reference/PBZ_Combat/retargeted_manifest.json").read_text(encoding="utf-8"))}
pbz_timings = json.loads((project / "Reference/PBZ_Combat/pbz_timing_summary.json").read_text(encoding="utf-8"))

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

data_dir = "/Game/Combat/Data"
ability_dir = "/Game/Combat/Data/Abilities"
input_dir = "/Game/Combat/Input"
bp_dir = "/Game/Combat/Blueprints"
for d in (data_dir, ability_dir, input_dir, bp_dir):
    lib.make_directory(d)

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

def extract_pbz_profile(ga_key, raw_len, default_rate=1.35):
    """Extract FULL multi-hit PBZ profile: StartDuration, ActDuration, ComboDuration, MaxSnapDistance,
    all hit windows, all motion-warp windows, all trail windows, and rotation windows."""
    ga_dir = project / "Reference/PBZ_Combat/Logic" / ga_key
    objs = {}
    if ga_key and ga_dir.is_dir():
        for jf in ga_dir.glob("*.json"):
            parts = jf.name.split(".")
            if len(parts) >= 3 and parts[1].isdigit():
                try:
                    objs[int(parts[1])] = json.loads(jf.read_text(encoding="utf-8-sig"))
                except Exception:
                    pass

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
                    rate_vals = [float(k.get("Value", 1.0)) for k in c.get("FloatCurve", {}).get("Keys", []) if float(k.get("Value", 1.0)) > 0.2]
            for ev in props.get("Actions", []):
                st = float(ev.get("StartTime", 0.0))
                dur = float(ev.get("duration", ev.get("Duration", 0.0)))
                ref = ev.get("Action", {}).get("ObjectPath", "")
                aid = int(ref.rsplit(".", 1)[1]) if "." in ref and ref.rsplit(".", 1)[1].isdigit() else -1
                atype = objs.get(aid, {}).get("Type", "")
                actions.append({"type": atype, "start": st, "end": st + dur})

    # Compute faithful playback rate from PBZ Rate curve (clamped to crisp action range)
    avg_rate = sum(rate_vals) / len(rate_vals) if rate_vals else default_rate
    eff_rate = round(max(1.15, min(1.55, avg_rate)), 2)

    hits = sorted([(a["start"], max(a["end"], a["start"] + 0.08)) for a in actions if "DurationBulletWithDeflect" in a["type"]])
    warps = sorted([(a["start"], max(a["end"], a["start"] + 0.12)) for a in actions if "MotionWarping" in a["type"]])
    trails = sorted([(a["start"], max(a["end"], a["start"] + 0.12)) for a in actions if "PBZWeaponTrail" in a["type"]])
    turns = sorted([(a["start"], max(a["end"], a["start"] + 0.15)) for a in actions if "RotationMode" in a["type"]])

    if not hits:
        hits = [(raw_len * 0.22, raw_len * 0.34)]
    if not warps:
        warps = [(max(0.04, hits[0][0] - 0.16), hits[0][0] + 0.04)]
    if not trails:
        trails = [(max(0.05, hits[0][0] - 0.06), hits[-1][1] + 0.05)]
    if not turns:
        turns = [(0.05, max(0.25, hits[0][0]))]

    last_hit_end = hits[-1][1]
    start_dur = float(phase_props.get("StartDuration", 0.15))
    act_dur = float(phase_props.get("ActDuration", max(0.65, last_hit_end - start_dur + 0.08)))
    combo_dur = float(phase_props.get("ComboDuration", 0.42))
    max_snap = float(phase_props.get("MaxSnapDistance", 380.0))

    # Combo window strictly opens ONLY AFTER full ActDuration AND final hit follow-through!
    combo_src_start = max(start_dur + act_dur, last_hit_end + 0.06)
    combo_src_end = min(raw_len - 0.05, combo_src_start + max(combo_dur, 0.40))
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

# Optional Niagara trail template already present in project
niagara_trail = lib.load_asset("/Game/Traversal/Presentation/FX/NS_SurfaceContact") if lib.does_asset_exist("/Game/Traversal/Presentation/FX/NS_SurfaceContact") else None

# ============================================================================
# 1. Build all 25 CombatAbilityDefinition DataAssets using real retargeted Montages
# ============================================================================
# Spec: (short_name, anim_stem, pbz_ga_key, play_rate, hp_dmg, posture_dmg, hit_event, kind)
ABILITY_SPECS = [
    ("AttackA",       "Hun_HeiMoShang_A",                 "GA_Hun_HeiMoShang_A",     1.35, 12.0, 14.0, "Combat.Event.LightHit", "combo"),
    ("AttackAA",      "Hun_HeiMoShang_AA",                "GA_Hun_HeiMoShang_AA",    1.35, 14.0, 16.0, "Combat.Event.LightHit", "combo"),
    ("AttackAAA",     "Hun_HeiMoShang_AAA",               "GA_Hun_HeiMoShang_AAA",   1.40, 16.0, 18.0, "Combat.Event.LightHit", "combo"),
    ("AttackAAAA",    "Hun_HeiMoShang_AAAA",              "GA_Hun_HeiMoShang_AAAA",  1.40, 18.0, 22.0, "Combat.Event.LightHit", "combo"),
    ("AttackAAAAA",   "Hun_HeiMoShang_AAAAA",             "GA_Hun_HeiMoShang_AAAAA", 1.35, 26.0, 32.0, "Combat.Event.HeavyHit", "finisher"),
    ("AttackAB",      "Hun_HeiMoShang_AB",                "GA_Hun_HeiMoShang_AB",    1.35, 20.0, 26.0, "Combat.Event.HeavyHit", "combo"),
    ("AttackABB",     "Hun_HeiMoShang_ABB",               "GA_Hun_HeiMoShang_ABB",   1.35, 28.0, 36.0, "Combat.Event.HeavyHit", "finisher"),
    ("AttackAAB",     "Hun_HeiMoShang_AAB",               "GA_Hun_HeiMoShang_AAB",   1.40, 22.0, 28.0, "Combat.Event.HeavyHit", "combo"),
    ("AttackAABB",    "Hun_HeiMoShang_AABB",              "GA_Hun_HeiMoShang_AABB",  1.35, 32.0, 42.0, "Combat.Event.HeavyHit", "finisher"),
    ("AttackAAAB",    "Hun_HeiMoShang_AAAB",              "GA_Hun_HeiMoShang_AAAB",  1.40, 24.0, 30.0, "Combat.Event.HeavyHit", "combo"),
    ("AttackAAABB",   "Hun_HeiMoShang_AAABB",             "GA_Hun_HeiMoShang_AAABB", 1.35, 34.0, 45.0, "Combat.Event.HeavyHit", "finisher"),
    ("AttackAAAAB",   "Hun_HeiMoShang_AAAAB",             "GA_Hun_HeiMoShang_AAAA",  1.35, 36.0, 48.0, "Combat.Event.HeavyHit", "finisher"),
    ("AttackB",       "Hun_HeiMoShang_B",                 "GA_Hun_HeiMoShang_B",     1.30, 22.0, 34.0, "Combat.Event.HeavyHit", "combo"),
    ("AttackBB",      "Hun_HeiMoShang_BB",                "GA_Hun_HeiMoShang_BB",    1.30, 26.0, 38.0, "Combat.Event.HeavyHit", "combo"),
    ("AttackBBB",     "Hun_HeiMoShang_BBB",               "GA_Hun_HeiMoShang_BBB",   1.30, 30.0, 44.0, "Combat.Event.HeavyHit", "combo"),
    ("AttackBBBB",    "Hun_HeiMoShang_BBBB",              "GA_Hun_HeiMoShang_BBBB",  1.30, 40.0, 56.0, "Combat.Event.HeavyHit", "finisher"),
    ("Skill01",       "Hun_HeiMoShang_Skill_01",          "",                        1.25, 35.0, 45.0, "Combat.Event.HeavyHit", "finisher"),
    ("UniqueSkill01", "Hun_HeiMoShang_Unique_Skill_01",   "",                        1.35, 50.0, 65.0, "Combat.Event.HeavyHit", "finisher"),
    ("AirAttackA",    "Hun_Long_JumpAttackA",             "GA_Hun_Long_Air_A",       1.30, 22.0, 28.0, "Combat.Event.HeavyHit", "air"),
    ("DashForward",   "Hun_TangBlade_Dash_F",             "",                        1.20, 0.0,  0.0,  "",                      "dash"),
    ("Dodge",         "Hun_TangBlade_Dodge_Back",         "",                        1.25, 0.0,  0.0,  "",                      "dodge"),
    ("Guard",         "Hun_TangBlade_HoldDeflect_Loop",   "",                        1.00, 0.0,  0.0,  "",                      "guard"),
    ("GuardSuccess",  "Hun_TangBlade_Deflect_success_RM", "",                        1.35, 0.0,  0.0,  "",                      "reaction"),
    ("GuardBreak",    "Hun_TangBlade_HoldDeflect_Fail",   "",                        1.25, 0.0,  0.0,  "",                      "reaction"),
    ("HeavyHit",      "Hun_TangBlade_Hit_Heavy_B_D",      "",                        1.20, 0.0,  0.0,  "",                      "reaction"),
]

ability_defs = {}
da_factory = u.DataAssetFactory()

for short_name, stem, ga_key, rate, hp_dmg, posture_dmg, hit_ev, kind in ABILITY_SPECS:
    m_info = manifest[stem]
    mtg = lib.load_asset(m_info["montage"])
    assert mtg, f"Missing montage {m_info['montage']}"
    # Smooth cubic cross-fade blend in/out so rapid combo chaining feels fluid, never snappy!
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
    ab = make_or_replace(f"DA_Ability_HeiMoShang_{short_name}", ability_dir, u.CombatAbilityDefinition, da_factory)
    ab_tag = f"CombatCombo.Ability.HeiMoShang.{short_name}"
    ab.set_editor_property("ability_tag", tag(ab_tag))
    ab.set_editor_property("ability_class", u.CombatGameplayAbility)
    ab.set_editor_property("montage", mtg)
    ab.set_editor_property("play_rate", rate)
    # Keep ultra-long PBZ lunges (AAB=680cm, AABB, AAAA, AAAAA, AirAttackA=378cm) crisp & Arena-contained while preserving momentum
    rm_scale = {"AttackAAB": 0.55, "AttackAABB": 0.62, "AttackAAAA": 0.65, "AttackAAAAA": 0.65, "AirAttackA": 0.55}.get(short_name, 1.0)
    ab.set_editor_property("root_motion_translation_scale", rm_scale)
    min_space = 172.0 if short_name == "AttackAABB" else (168.0 if short_name == "AirAttackA" else (132.0 if kind in ("combo", "finisher", "air") else 0.0))
    ab.set_editor_property("min_target_spacing", min_space)
    # Block starting combat while actively traversing (ladder/rope/wall)
    ab.set_editor_property("blocked_owner_tags", tag_container(["State.Traversal.Active"]))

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
        prof = extract_pbz_profile(ga_key, raw_len, default_rate=rate)
        eff_rate = prof["rate"]
        ab.set_editor_property("play_rate", eff_rate)

        combo_s = prof["combo_src_start"] / eff_rate
        combo_e = max(combo_s + 0.36, prof["combo_src_end"] / eff_rate)
        # Preinput opens 0.28s right before ComboWindow (strictly < InputBufferSeconds=0.45s so early taps NEVER expire before ComboWindow!)
        pre_s = max(0.10, combo_s - 0.28)
        # DodgeCancel opens after the final strike lands (or slightly before ComboWindow)
        last_hit_e = prof["hits"][-1][1] / eff_rate
        dodge_s = max(0.14, min(combo_s - 0.06, last_hit_e))
        move_s = combo_s + 0.20
        eff_dur = min(raw_len / eff_rate, max(move_s + 0.36, combo_e + 0.22))
        combo_e = min(eff_dur, combo_e)
        ab.set_editor_property("duration_override", round(eff_dur, 3))

        if kind == "air":
            ab.set_editor_property("activation_owned_tags", tag_container(["Combat.State.AirAttackUsed"]))
            # Hun_Long_JumpAttackA already bakes +178->+253cm aerial somersault into pelvis relative to root=0;
            # keep capsule descending cleanly (1.8x -> 5.0x PBZ GAA_GravityModify) so apex stays natural & feet hit floor dead-on!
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

        # Rotation / AttackTurn windows (merge first turn window)
        t0s, t0e = prof["turns"][0][0] / eff_rate, prof["turns"][0][1] / eff_rate
        add_win("AttackTurn Window", "CombatCombo.Window.AttackTurn", t0s, min(eff_dur, max(t0s + 0.15, t0e)), (0.92, 0.80, 0.26))
        add_win("Preinput Window", "CombatCombo.Window.Preinput", pre_s, combo_s, (0.42, 0.68, 0.92))
        add_win("Combo Window", "CombatCombo.Window.Combo", combo_s, combo_e, (0.24, 0.80, 0.56))
        if kind == "finisher":
            first_hs = prof["hits"][0][0] / eff_rate
            add_win("HyperArmor Window", "CombatCombo.Window.HyperArmor", max(0.05, first_hs - 0.08), min(eff_dur, last_hit_e + 0.05), (0.95, 0.52, 0.22))
        add_win("DodgeCancel Window", "CombatCombo.Window.DodgeCancel", dodge_s, eff_dur, (0.64, 0.46, 0.88))
        add_win("MovingCancel Window", "CombatCombo.Window.MovingCancel", move_s, eff_dur, (0.36, 0.78, 0.94))

        # All PBZ MotionWarp snap windows
        for wi, (ws_src, we_src) in enumerate(prof["warps"]):
            ws, we = ws_src / eff_rate, we_src / eff_rate
            if ws >= eff_dur - 0.05:
                continue
            t_warp = u.new_object(u.CombatTask_MotionWarp, outer=ab)
            t_warp.set_editor_property("task_name", f"攻击吸附 #{wi + 1}")
            t_warp.set_editor_property("start_time", round(max(0.02, ws), 3))
            t_warp.set_editor_property("end_time", round(min(eff_dur, max(ws + 0.10, we)), 3))
            t_warp.set_editor_property("search_radius", max(420.0, prof["max_snap"]))
            t_warp.set_editor_property("desired_stop_distance", 158.0)
            t_warp.set_editor_property("max_warp_translation", min(320.0, prof["max_snap"] * 0.7))
            tasks.append(t_warp)

        # All PBZ multi-hit MeleeHitbox windows (split total damage evenly across hits so total DPS stays crisp!)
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
            t_hit.set_editor_property("hit_radius", 56.0)
            t_hit.set_editor_property("forward_offset", 45.0)
            t_hit.set_editor_property("reach_length", 175.0)
            t_hit.set_editor_property("health_damage", per_hp)
            t_hit.set_editor_property("posture_damage", per_posture)
            t_hit.set_editor_property("parry_reflect_posture_damage", 35.0)
            # Final strike of multi-hit uses configured hit_ev (e.g. HeavyHit), earlier light taps use LightHit
            ev_name = hit_ev if (hi == num_hits - 1) else "Combat.Event.LightHit"
            if ev_name:
                t_hit.set_editor_property("hit_event_tag", tag(ev_name))
            tasks.append(t_hit)

        # HitStop on final heavy hit
        if kind == "finisher" or posture_dmg >= 26.0:
            last_hs = prof["hits"][-1][0] / eff_rate
            t_stop = u.new_object(u.CombatTask_HitStop, outer=ab)
            t_stop.set_editor_property("task_name", "命中顿帧 (HitStop)")
            t_stop.set_editor_property("start_time", round(last_hs + 0.02, 3))
            t_stop.set_editor_property("end_time", round(min(eff_dur, last_hs + 0.08), 3))
            t_stop.set_editor_property("time_dilation", 0.18)
            t_stop.set_editor_property("only_when_hit_confirmed", True)
            tasks.append(t_stop)

        # Niagara weapon trails synced to PBZ trail windows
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
        ab.set_editor_property("duration_override", 0.90)
        ab.set_editor_property("activation_owned_tags", tag_container(["Combat.State.Guarding"]))
        add_win("Parry Window", "CombatCombo.Window.Parry", 0.0, 0.24, (0.98, 0.82, 0.22))
        add_win("DodgeCancel Window", "CombatCombo.Window.DodgeCancel", 0.12, 0.90, (0.64, 0.46, 0.88))
        add_win("MovingCancel Window", "CombatCombo.Window.MovingCancel", 0.26, 0.90, (0.36, 0.78, 0.94))

    else:  # reaction: GuardSuccess / GuardBreak / HeavyHit
        eff_dur = 0.85 if short_name == "GuardSuccess" else 1.15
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
    assert ok, f"Ability {short_name} failed validation: {err_list} (raw={res!r})"
    lib.save_loaded_asset(ab, False)
    ability_defs[short_name] = ab

u.log(f"COMBAT_ABILITIES_BUILT count={len(ability_defs)}")

# ============================================================================
# 2. Build DA_AbilityRegistry
# ============================================================================
da_factory.set_editor_property("data_asset_class", u.CombatAbilityRegistry)
registry = make_or_replace("DA_AbilityRegistry", data_dir, u.CombatAbilityRegistry, da_factory)
reg_entries = []
for short_name, ab in ability_defs.items():
    e = u.CombatAbilityRegistryEntry()
    e.set_editor_property("ability_tag", tag(f"CombatCombo.Ability.HeiMoShang.{short_name}"))
    e.set_editor_property("ability_definition", ab)
    reg_entries.append(e)
registry.set_editor_property("entries", reg_entries)
lib.save_loaded_asset(registry, False)

# ============================================================================
# 3. Build DT_ComboDefinitions (Full 20-node HeiMoShang complex combo tree!)
# ============================================================================
dt_factory = u.DataTableFactory()
dt_factory.set_editor_property("struct", u.CombatComboNodeRow.static_struct())
nodes_dt = make_or_replace("DT_ComboDefinitions", data_dir, u.DataTable, dt_factory)

def tr(intent, target_node, req_win=None, req_src=None, blk_src=None, prio=100):
    return {
        "TriggerInputIntentTag": {"TagName": intent} if intent else {},
        "TriggerEventTag": {},
        "TargetComboTag": {"TagName": f"CombatCombo.Node.HeiMoShang.{target_node}" if target_node != "Entry" else "CombatCombo.Node.Entry"},
        "RequiredWindowTags": {"GameplayTags": [{"TagName": w} for w in (req_win or [])]},
        "RequiredSourceTags": {"GameplayTags": [{"TagName": s} for s in (req_src or [])]},
        "BlockedSourceTags": {"GameplayTags": [{"TagName": b} for b in (blk_src or [])]},
        "TransitionPriority": prio,
    }

COMBO_WIN = ["CombatCombo.Window.Combo"]
NODE_ROWS = [
    # Entry root -> AirAttackA (prio 200), UniqueSkill01 (chord, prio 250), Skill01 (prio 180), AttackA (Light), AttackB (Heavy)
    ("Entry", "CombatCombo.Node.Entry", "", (0, 300), [
        tr("CombatInput.Intent.Light", "AirAttackA", [], ["Combat.State.InAir"], ["Combat.State.AirAttackUsed"], 200),
        tr("CombatInput.Intent.LightHeavy", "UniqueSkill01", [], [], [], 250),
        tr("CombatInput.Intent.SkillE", "Skill01", [], [], [], 180),
        tr("CombatInput.Intent.Light", "AttackA", [], [], [], 100),
        tr("CombatInput.Intent.Heavy", "AttackB", [], [], [], 100),
    ]),
    # Light spine: A -> AA -> AAA -> AAAA -> AAAAA (each branches into Heavy!)
    ("Attack_A",     "CombatCombo.Node.HeiMoShang.AttackA",     "CombatCombo.Ability.HeiMoShang.AttackA",     (260, 100), [
        tr("CombatInput.Intent.Light", "AttackAA", COMBO_WIN, [], [], 100),
        tr("CombatInput.Intent.Heavy", "AttackAB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.LightHeavy", "UniqueSkill01", COMBO_WIN, [], [], 220),
    ]),
    ("Attack_AA",    "CombatCombo.Node.HeiMoShang.AttackAA",    "CombatCombo.Ability.HeiMoShang.AttackAA",    (520, 100), [
        tr("CombatInput.Intent.Light", "AttackAAA", COMBO_WIN, [], [], 100),
        tr("CombatInput.Intent.Heavy", "AttackAAB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.LightHeavy", "UniqueSkill01", COMBO_WIN, [], [], 220),
    ]),
    ("Attack_AAA",   "CombatCombo.Node.HeiMoShang.AttackAAA",   "CombatCombo.Ability.HeiMoShang.AttackAAA",   (780, 100), [
        tr("CombatInput.Intent.Light", "AttackAAAA", COMBO_WIN, [], [], 100),
        tr("CombatInput.Intent.Heavy", "AttackAAAB", COMBO_WIN, [], [], 110),
    ]),
    ("Attack_AAAA",  "CombatCombo.Node.HeiMoShang.AttackAAAA",  "CombatCombo.Ability.HeiMoShang.AttackAAAA",  (1040, 100), [
        tr("CombatInput.Intent.Light", "AttackAAAAA", COMBO_WIN, [], [], 100),
        tr("CombatInput.Intent.Heavy", "AttackAAAAB", COMBO_WIN, [], [], 110),
    ]),
    ("Attack_AAAAA", "CombatCombo.Node.HeiMoShang.AttackAAAAA", "CombatCombo.Ability.HeiMoShang.AttackAAAAA", (1300, 100), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
        tr("CombatInput.Intent.Heavy", "AttackB", COMBO_WIN, [], [], 90),
    ]),
    # Branch 1: AB -> ABB -> loop A/B
    ("Attack_AB",    "CombatCombo.Node.HeiMoShang.AttackAB",    "CombatCombo.Ability.HeiMoShang.AttackAB",    (520, 260), [
        tr("CombatInput.Intent.Heavy", "AttackABB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    ("Attack_ABB",   "CombatCombo.Node.HeiMoShang.AttackABB",   "CombatCombo.Ability.HeiMoShang.AttackABB",   (780, 260), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
        tr("CombatInput.Intent.Heavy", "AttackB", COMBO_WIN, [], [], 90),
    ]),
    # Branch 2: AAB -> AABB -> loop A/B
    ("Attack_AAB",   "CombatCombo.Node.HeiMoShang.AttackAAB",   "CombatCombo.Ability.HeiMoShang.AttackAAB",   (780, 420), [
        tr("CombatInput.Intent.Heavy", "AttackAABB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    ("Attack_AABB",  "CombatCombo.Node.HeiMoShang.AttackAABB",  "CombatCombo.Ability.HeiMoShang.AttackAABB",  (1040, 420), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
        tr("CombatInput.Intent.Heavy", "AttackB", COMBO_WIN, [], [], 90),
    ]),
    # Branch 3: AAAB -> AAABB -> loop A/B
    ("Attack_AAAB",  "CombatCombo.Node.HeiMoShang.AttackAAAB",  "CombatCombo.Ability.HeiMoShang.AttackAAAB",  (1040, 580), [
        tr("CombatInput.Intent.Heavy", "AttackAAABB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    ("Attack_AAABB", "CombatCombo.Node.HeiMoShang.AttackAAABB", "CombatCombo.Ability.HeiMoShang.AttackAAABB", (1300, 580), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
        tr("CombatInput.Intent.Heavy", "AttackB", COMBO_WIN, [], [], 90),
    ]),
    # Branch 4: AAAAB finisher
    ("Attack_AAAAB", "CombatCombo.Node.HeiMoShang.AttackAAAAB", "CombatCombo.Ability.HeiMoShang.AttackAAAAB", (1300, 260), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    # Heavy spine: B -> BB -> BBB -> BBBB
    ("Attack_B",     "CombatCombo.Node.HeiMoShang.AttackB",     "CombatCombo.Ability.HeiMoShang.AttackB",     (260, 740), [
        tr("CombatInput.Intent.Heavy", "AttackBB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    ("Attack_BB",    "CombatCombo.Node.HeiMoShang.AttackBB",    "CombatCombo.Ability.HeiMoShang.AttackBB",    (520, 740), [
        tr("CombatInput.Intent.Heavy", "AttackBBB", COMBO_WIN, [], [], 110),
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    ("Attack_BBB",   "CombatCombo.Node.HeiMoShang.AttackBBB",   "CombatCombo.Ability.HeiMoShang.AttackBBB",   (780, 740), [
        tr("CombatInput.Intent.Heavy", "AttackBBBB", COMBO_WIN, [], [], 110),
    ]),
    ("Attack_BBBB",  "CombatCombo.Node.HeiMoShang.AttackBBBB",  "CombatCombo.Ability.HeiMoShang.AttackBBBB",  (1040, 740), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 90),
    ]),
    # Specials & Air & Dash
    ("Skill_01",       "CombatCombo.Node.HeiMoShang.Skill01",       "CombatCombo.Ability.HeiMoShang.Skill01",       (260, 900), []),
    ("UniqueSkill_01", "CombatCombo.Node.HeiMoShang.UniqueSkill01", "CombatCombo.Ability.HeiMoShang.UniqueSkill01", (520, 900), []),
    ("AirAttack_A",    "CombatCombo.Node.HeiMoShang.AirAttackA",    "CombatCombo.Ability.HeiMoShang.AirAttackA",    (260, -80), []),
    ("Dash_Forward",   "CombatCombo.Node.HeiMoShang.DashForward",   "CombatCombo.Ability.HeiMoShang.DashForward",   (780, 900), [
        tr("CombatInput.Intent.Light", "AttackA", COMBO_WIN, [], [], 100),
        tr("CombatInput.Intent.Heavy", "AttackB", COMBO_WIN, [], [], 100),
    ]),
]

json_rows = []
for row_name, ctag, atag, pos, transitions in NODE_ROWS:
    json_rows.append({
        "Name": row_name,
        "ComboTag": {"TagName": ctag},
        "AbilityTag": {"TagName": atag} if atag else {},
        "GrantedTags": {"GameplayTags": []},
        "Transitions": transitions,
        "EditorPosition": {"X": float(pos[0]), "Y": float(pos[1])},
    })

assert u.DataTableFunctionLibrary.fill_data_table_from_json_string(nodes_dt, json.dumps(json_rows)), "Failed filling DT_ComboDefinitions"
lib.save_loaded_asset(nodes_dt, False)
u.log(f"COMBAT_DT_BUILT rows={len(json_rows)}")

# ============================================================================
# 4. Build DA_Combo_HeiMoShang (with 5 Global / Reaction Skills!)
# ============================================================================
da_factory.set_editor_property("data_asset_class", u.CombatComboConfig)
combo_cfg = make_or_replace("DA_Combo_HeiMoShang", data_dir, u.CombatComboConfig, da_factory)
combo_cfg.set_editor_property("nodes_table", nodes_dt)
combo_cfg.set_editor_property("ability_registry", registry)
combo_cfg.set_editor_property("entry_combo_tag", tag("CombatCombo.Node.Entry"))
combo_cfg.set_editor_property("preinput_window_tag", tag("CombatCombo.Window.Preinput"))
combo_cfg.set_editor_property("input_buffer_seconds", 0.45)

def make_global(disp, kind_enum, ab_short, intent=None, ev=None, can_int=True, int_wins=None, blk=None, prio=200):
    g = u.CombatGlobalAbilityEntry()
    g.set_editor_property("display_name", disp)
    g.set_editor_property("kind", kind_enum)
    g.set_editor_property("ability_tag", tag(f"CombatCombo.Ability.HeiMoShang.{ab_short}"))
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

globals_list = [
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
]
combo_cfg.set_editor_property("global_abilities", globals_list)

val_res = combo_cfg.validate_combo_config()
if isinstance(val_res, tuple):
    val_ok, val_errs = bool(val_res[0]), list(val_res[1])
elif isinstance(val_res, bool):
    val_ok, val_errs = val_res, []
else:
    val_errs = list(val_res)
    val_ok = (len(val_errs) == 0)
assert val_ok, f"DA_Combo_HeiMoShang validation failed: {val_errs} (raw={val_res!r})"
lib.save_loaded_asset(combo_cfg, False)
u.log("COMBAT_CONFIG_VALIDATED_OK")

# ============================================================================
# 5. Build Enhanced Input assets (IA_Combat_* + IMC_Combat) & DA_Input_HeiMoShang
# ============================================================================
ia_factory = u.DataAssetFactory()
ia_factory.set_editor_property("data_asset_class", u.InputAction)
ia_map = {}
for ia_name, key_name in [
    ("IA_Combat_Light",  "LeftMouseButton"),
    ("IA_Combat_Heavy",  "RightMouseButton"),
    ("IA_Combat_Dodge",  "LeftShift"),
    ("IA_Combat_Guard",  "Q"),
    ("IA_Combat_SkillE", "R"),
]:
    ia = make_or_replace(ia_name, input_dir, u.InputAction, ia_factory)
    ia.set_editor_property("value_type", u.InputActionValueType.BOOLEAN)
    if ia_name in ("IA_Combat_Light", "IA_Combat_Heavy", "IA_Combat_Dodge"):
        ia.set_editor_property("consume_input", False)  # shared with IMC_Traversal
    lib.save_loaded_asset(ia, False)
    ia_map[ia_name] = (ia, key_name)

imc_factory = u.DataAssetFactory()
imc_factory.set_editor_property("data_asset_class", u.InputMappingContext)
imc = make_or_replace("IMC_Combat", input_dir, u.InputMappingContext, imc_factory)
for ia_name, (ia, key_name) in ia_map.items():
    k = u.Key()
    k.import_text(key_name)
    imc.map_key(ia, k)
lib.save_loaded_asset(imc, False)

da_factory.set_editor_property("data_asset_class", u.CombatInputConfig)
input_cfg = make_or_replace("DA_Input_HeiMoShang", data_dir, u.CombatInputConfig, da_factory)
input_cfg.set_editor_property("default_mapping_context", imc)
input_cfg.set_editor_property("mapping_priority", 5)

bindings = []
for src_tag, ia_name in [
    ("CombatInput.Source.Light",  "IA_Combat_Light"),
    ("CombatInput.Source.Heavy",  "IA_Combat_Heavy"),
    ("CombatInput.Source.Dodge",  "IA_Combat_Dodge"),
    ("CombatInput.Source.Guard",  "IA_Combat_Guard"),
    ("CombatInput.Source.SkillE", "IA_Combat_SkillE"),
]:
    b = u.CombatInputBinding()
    b.set_editor_property("input_tag", tag(src_tag))
    b.set_editor_property("input_action", ia_map[ia_name][0])
    bindings.append(b)
input_cfg.set_editor_property("input_bindings", bindings)

intent_cfgs = []
for src_tag, int_tag, prio in [
    ("CombatInput.Source.Light",  "CombatInput.Intent.Light",  100),
    ("CombatInput.Source.Heavy",  "CombatInput.Intent.Heavy",  110),
    ("CombatInput.Source.Guard",  "CombatInput.Intent.Guard",  130),
    ("CombatInput.Source.Dodge",  "CombatInput.Intent.Dodge",  150),
    ("CombatInput.Source.SkillE", "CombatInput.Intent.SkillE", 140),
]:
    ic = u.CombatInputIntentConfig()
    ic.set_editor_property("source_input_tag", tag(src_tag))
    ic.set_editor_property("trigger_event", u.CombatInputTriggerEvent.STARTED)
    ic.set_editor_property("input_intent_tag", tag(int_tag))
    ic.set_editor_property("priority", prio)
    ic.set_editor_property("allow_repeated_while_held", False)
    intent_cfgs.append(ic)
input_cfg.set_editor_property("input_intent_configs", intent_cfgs)

chord = u.CombatInputCombinationConfig()
chord.set_editor_property("required_source_tags", [tag("CombatInput.Source.Light"), tag("CombatInput.Source.Heavy")])
chord.set_editor_property("max_chord_window_seconds", 0.08)
chord.set_editor_property("output_intent_tag", tag("CombatInput.Intent.LightHeavy"))
chord.set_editor_property("priority", 250)
input_cfg.set_editor_property("input_combination_configs", [chord])
lib.save_loaded_asset(input_cfg, False)

# ============================================================================
# 6. Wire DA_Input_HeiMoShang, DA_Combo_HeiMoShang & real SM_HeiMoShang onto BP_PBZPlayerCharacter
# ============================================================================
player_bp = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
assert player_bp, "Missing BP_PBZPlayerCharacter"
player_cdo = u.get_default_object(player_bp.generated_class())
player_cdo.get_editor_property("combat_input_resolver").set_editor_property("input_config", input_cfg)
player_cdo.get_editor_property("combat_combo").set_editor_property("combo_config", combo_cfg)

sword_sm = lib.load_asset("/Game/Combat/Weapons/HeiMoShang/Hun_HeiMoShang_SM/StaticMeshes/SM_HeiMoShang")
if sword_sm:
    wcomp = player_cdo.get_editor_property("weapon_mesh")
    wcomp.set_static_mesh(sword_sm)
    idle_q = u.Quat(-0.258855, -0.352326, 0.578309, 0.688781)
    wcomp.set_editor_property("relative_location", u.Vector(-8.6591, 3.4260, 1.4383))
    wcomp.set_editor_property("relative_rotation", idle_q.rotator())
    wcomp.set_editor_property("relative_scale3d", u.Vector(1.0, 1.0, 1.0))
    cur_sock = str(wcomp.get_attach_socket_name())
    u.log(f"WEAPON_MOUNTED_ON_PLAYER SM_HeiMoShang socket={cur_sock}")
    assert cur_sock == "hand_r", f"Expected hand_r socket on WeaponMesh CDO, got {cur_sock}"
u.BlueprintEditorLibrary.compile_blueprint(player_bp)
assert lib.save_loaded_asset(player_bp, False)

# ============================================================================
# 7. Create Manny-skinned BP_CombatDummy & place Sparring Arena in L_TraversalTest
# ============================================================================
bp_factory = u.BlueprintFactory()
bp_factory.set_editor_property("parent_class", u.CombatDummyCharacter)
dummy_bp = make_or_replace("BP_CombatDummy", bp_dir, u.Blueprint, bp_factory)
dummy_cdo = u.get_default_object(dummy_bp.generated_class())
manny_mesh = lib.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")
manny_abp = lib.load_asset("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed")
if manny_mesh:
    mcomp = dummy_cdo.get_editor_property("mesh")
    mcomp.set_editor_property("skeletal_mesh_asset", manny_mesh)
    mcomp.set_editor_property("relative_location", u.Vector(0.0, 0.0, -96.0))
    mcomp.set_editor_property("relative_rotation", u.Rotator(0.0, 0.0, -90.0))
    if manny_abp:
        mcomp.set_editor_property("anim_class", manny_abp.generated_class())
dummy_cdo.set_editor_property("reaction_combo_config", combo_cfg)
dummy_cdo.set_editor_property("initial_health", 250.0)
dummy_cdo.set_editor_property("initial_posture", 100.0)
u.BlueprintEditorLibrary.compile_blueprint(dummy_bp)
assert lib.save_loaded_asset(dummy_bp, False)

# Place Sparring Arena cleanly in L_TraversalTest at (-1600, -1400, 0) away from all 8 traversal areas
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")

FOLDER = "Combat/HeiMoShangArena"
for a in actors.get_all_level_actors():
    if str(a.get_folder_path()) == FOLDER or a.get_actor_label().startswith("HeiMoShang "):
        actors.destroy_actor(a)

# Place Sparring Arena cleanly on L_TraversalTest's existing main floor (NO duplicate Z=0 slab -> zero Z-fighting!)
# Add 4 sleek stone corner marker pillars well outside the combat ring (±850cm) so acrobatic combos stay completely clear.
cyl_mesh = lib.load_asset("/Engine/BasicShapes/Cylinder.Cylinder")
for idx_p, (px, py) in enumerate([(-2450.0, -2250.0), (-750.0, -2250.0), (-2450.0, -550.0), (-750.0, -550.0)]):
    pillar = actors.spawn_actor_from_class(u.StaticMeshActor, u.Vector(px, py, 140.0), u.Rotator())
    pillar.set_actor_label(f"HeiMoShang Pillar {idx_p + 1}")
    pillar.set_folder_path(FOLDER)
    pillar.static_mesh_component.set_static_mesh(cyl_mesh)
    pillar.set_actor_scale3d(u.Vector(0.45, 0.45, 2.8))

dummy_actor = actors.spawn_actor_from_class(dummy_bp.generated_class(), u.Vector(-1400.0, -1400.0, 96.0), u.Rotator(0.0, 0.0, 180.0))
dummy_actor.set_actor_label("HeiMoShang Training Dummy")
dummy_actor.set_folder_path(FOLDER)

assert levels.save_current_level()
u.log("HEIMOSHANG_COMBAT_SUITE_READY")
