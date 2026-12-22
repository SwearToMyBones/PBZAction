"""Bake RopeSwing motion data to the review folder only."""


import json
import sys
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

logic_dir = project / "Reference/PBZ_Traversal/Logic/RopeSwing"
objects = {
    int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
    for f in logic_dir.glob("GA_ASM_RopeSwing.*.json")
}
timelines = {
    o["Name"]: o["Properties"]
    for o in objects.values()
    if o["Type"] == "LGATimeline"
}


def rate_keys(tl_name):
    tl = timelines[tl_name]
    return next(
        (
            c["FloatCurve"]["Keys"]
            for c in tl.get("FloatCurves", [])
            if c["CurveName"] == "Rate"
        ),
        [],
    )


def find_event_time(tl_name, tag_suffix):
    tl = timelines[tl_name]
    for ev in tl.get("Actions", []):
        ref = ev.get("Action", {}).get("ObjectPath", "")
        if "." not in ref:
            continue
        act = objects.get(int(ref.rsplit(".", 1)[1]))
        if not act:
            continue
        props = act.get("Properties", {})
        for key in ("Event Tag", "State Tag"):
            tn = props.get(key, {}).get("TagName", "")
            if tn.endswith(tag_suffix):
                return float(ev["StartTime"])
    return -1.0


def skip_end(tl_name):
    tl = timelines[tl_name]
    for ev in tl.get("Actions", []):
        ref = ev.get("Action", {}).get("ObjectPath", "")
        if "." not in ref:
            continue
        act = objects.get(int(ref.rsplit(".", 1)[1]))
        if act and act.get("Type") == "LGAAction_SkipSection":
            return float(ev["StartTime"] + ev.get("duration", 0.0))
    return 0.0


def bake_swing(asset_name, tl_name, end_t, touchdown_t):
    anim = lib.load_asset("/Game/RopeSwing/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    length = anim.get_play_length()
    t_start = skip_end(tl_name)
    t_end = min(end_t, length)
    options = u.AnimPoseEvaluationOptions()

    samples = []
    t = t_start
    while True:
        pose = anim.get_anim_pose_at_time(min(length, max(0.0, t)), options)
        p = pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation
        s = u.RopeSwingSample()
        s.set_editor_property("root", u.Vector(p.x, p.y, p.z))
        s.set_editor_property("source_time", float(t))
        samples.append(s)
        if t >= t_end:
            break
        t = min(t_end, t + max(0.25, playback_rate(keys, t)) / 120.0)

    grab_t = find_event_time(tl_name, "RopeSwing.Grab")
    rel_t = find_event_time(tl_name, "RopeSwing.Release")
    cancel_t = find_event_time(tl_name, "Interrupt.Cancel")

    motion = u.RopeSwingMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("grab_time", grab_t)
    motion.set_editor_property("release_time", rel_t)
    motion.set_editor_property("touchdown_time", float(touchdown_t))
    motion.set_editor_property("cancel_time", cancel_t)
    u.log(
        f"ROPESWING_BAKE {asset_name} ({tl_name}) samples={len(samples)} "
        f"[{t_start:.2f}..{t_end:.2f}s] grab={grab_t:.2f}s rel={rel_t:.2f}s land={touchdown_t:.2f}s cancel={cancel_t:.2f}s"
    )
    return motion


motions = {
    "StyleA": bake_swing("Hun_Rope_Swing_1", "StyleA", end_t=4.85, touchdown_t=3.85),
    "StyleB": bake_swing("Hun_Rope_Swing_2", "StyleB", end_t=4.95, touchdown_t=3.85),
}

from TraversalAssets.Staging import stage
stage("RopeSwing", "/Game/Traversal/RopeSwing/DA_RopeSwingMotion", motions=motions)
