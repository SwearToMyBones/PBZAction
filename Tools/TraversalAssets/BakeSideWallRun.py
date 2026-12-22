"""Bake SideWallRun motion data to the review folder only."""


import json
import sys
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

logic_dir = project / "Reference/PBZ_Traversal/Logic/SideRunning"
objects = {
    int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
    for f in logic_dir.glob("*.json")
}
timelines = {
    o["Name"]: o["Properties"]
    for o in objects.values()
    if o["Type"] == "LGATimeline"
}

WALL_RADIUS = 141.0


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


def cancel_time(tl_name, time_offset=0.0):
    tl = timelines[tl_name]
    for event in tl.get("Actions", []):
        action = objects[int(event["Action"]["ObjectPath"].split(".")[-1])]
        if (
            action.get("Properties", {}).get("State Tag", {}).get("TagName")
            == "CharacterState.SpecialMove.Interrupt.Cancel"
        ):
            return event["StartTime"] + time_offset
    return -1.0


def bake_run(asset_name, tl_name, side, attach_t, detach_t):
    """Bake wall-run entry + continuous run segment (outward = 141 + side * root.x)."""
    anim = lib.load_asset("/Game/SideRun/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    end = min(detach_t + 0.06, anim.get_play_length())
    options = u.AnimPoseEvaluationOptions()

    def root(t):
        pose = anim.get_anim_pose_at_time(min(anim.get_play_length(), max(0.0, t)), options)
        return pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation

    samples = []
    t = 0.0
    while True:
        p = root(t)
        outward = WALL_RADIUS + side * p.x
        samples.append(u.Vector4(p.y, outward, max(0.0, p.z), t))
        if t >= end:
            break
        t = min(end, t + max(0.25, playback_rate(keys, t)) / 120.0)

    motion = u.SideRunMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("wall_attach_time", attach_t)
    motion.set_editor_property("wall_detach_time", detach_t)
    motion.set_editor_property("touchdown_time", -1.0)
    motion.set_editor_property("cancel_time", -1.0)
    u.log(f"SIDERUN_BAKE {asset_name} ({tl_name}) samples={len(samples)} [{samples[0].w:.2f}..{samples[-1].w:.2f}s]")
    return motion


def bake_switch(asset_name, tl_name):
    """Bake L_To_R or R_To_L mid-air wall-to-wall switch using PBZ SkipSection and Rate curve."""
    anim = lib.load_asset("/Game/SideRun/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    tl = timelines[tl_name]
    keys = rate_keys(tl_name)
    start = 0.0
    for event in tl.get("Actions", []):
        action = objects[int(event["Action"]["ObjectPath"].split(".")[-1])]
        if action["Type"] == "LGAAction_SkipSection":
            start = event["StartTime"] + event["duration"]
    end = min(tl.get("SequenceLength", 1.14), anim.get_play_length())
    options = u.AnimPoseEvaluationOptions()

    def root(t):
        pose = anim.get_anim_pose_at_time(min(anim.get_play_length(), max(0.0, t)), options)
        return pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation

    samples = []
    t = start
    while True:
        p = root(t)
        # Store raw root.x in Y so component normalizes cross-chasm progress 0..1 cleanly.
        samples.append(u.Vector4(p.y, p.x, p.z, t))
        if t >= end:
            break
        t = min(end, t + max(0.25, playback_rate(keys, t)) / 120.0)

    motion = u.SideRunMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("wall_attach_time", 0.0)
    motion.set_editor_property("wall_detach_time", end)
    motion.set_editor_property("touchdown_time", -1.0)
    motion.set_editor_property("cancel_time", -1.0)
    u.log(f"SIDERUN_BAKE {asset_name} ({tl_name}) samples={len(samples)} [{samples[0].w:.2f}..{samples[-1].w:.2f}s]")
    return motion


def bake_jumpout(asset_name, tl_name, side, seg_start=2.56, seg_end=4.70):
    """Bake PBZ PosesearchJumpOut_L/R (starts at 2.56s inside the 16M IdleStart sequence)."""
    anim = lib.load_asset("/Game/SideRun/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    end = min(seg_end, anim.get_play_length())
    options = u.AnimPoseEvaluationOptions()

    def root(t):
        pose = anim.get_anim_pose_at_time(min(anim.get_play_length(), max(0.0, t)), options)
        return pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation

    samples = []
    t = seg_start
    touchdown = -1.0
    while True:
        p = root(t)
        outward = WALL_RADIUS + side * p.x
        z = max(0.0, p.z)
        if touchdown < 0.0 and t > seg_start + 0.55 and z <= 1.5:
            touchdown = t
        samples.append(u.Vector4(p.y, outward, z, t))
        if t >= end:
            break
        # PosesearchJumpOut timeline time is relative to seg_start!
        tl_t = t - seg_start
        t = min(end, t + max(0.25, playback_rate(keys, tl_t)) / 120.0)

    cancel = cancel_time(tl_name, time_offset=seg_start)
    motion = u.SideRunMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("wall_attach_time", seg_start)
    motion.set_editor_property("wall_detach_time", end)
    motion.set_editor_property("touchdown_time", touchdown if touchdown > 0 else 3.50)
    motion.set_editor_property("cancel_time", cancel)
    u.log(
        f"SIDERUN_BAKE {asset_name} ({tl_name}) samples={len(samples)} "
        f"[{samples[0].w:.2f}..{samples[-1].w:.2f}s] touchdown={touchdown:.2f}s cancel={cancel:.2f}s"
    )
    return motion


motions = {
    "EntryIdleL": bake_run("Hun_Wall_Run_L_16M_IdleStart", "Start_L_16M_MM", -1, 0.65, 2.50),
    "EntryRunL": bake_run("Hun_Wall_Run_L_16M_RunStart", "Start_L_16M_MM_Run", -1, 1.20, 3.06),
    "EntryIdleR": bake_run("Hun_Wall_Run_R_16M_IdleStart", "Start_R_16M_MM", +1, 0.65, 2.50),
    "EntryRunR": bake_run("Hun_Wall_Run_R_16M_RunStart", "Start_R_16M_MM_Run", +1, 0.94, 2.84),
    "SwitchLToR": bake_switch("Hun_Wall_Run_L_To_R", "L_To_R"),
    "SwitchRToL": bake_switch("Hun_Wall_Run_R_To_L", "R_To_L"),
    "JumpOutL": bake_jumpout("Hun_Wall_Run_L_16M_IdleStart", "PosesearchJumpOut_L", -1),
    "JumpOutR": bake_jumpout("Hun_Wall_Run_R_16M_IdleStart", "PosesearchJumpOut_R", +1),
}
from TraversalAssets.Staging import stage
stage("SideWallRun", "/Game/Traversal/SideWallRun/DA_SideWallRunMotion", motions=motions)
