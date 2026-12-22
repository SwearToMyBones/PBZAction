"""Bake DownSlide motion data to the review folder only."""


import json
import math
import sys
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

logic_dir = project / "Reference/PBZ_Traversal/Logic/DownSliding"
objects = {
    int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
    for f in logic_dir.glob("*.json")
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


def cancel_time(tl_name):
    tl = timelines[tl_name]
    for event in tl.get("Actions", []):
        action = objects[int(event["Action"]["ObjectPath"].split(".")[-1])]
        if (
            action.get("Properties", {}).get("State Tag", {}).get("TagName")
            == "CharacterState.SpecialMove.Interrupt.Cancel"
        ):
            return float(event["StartTime"])
    return -1.0


def bake_motion(asset_name, tl_name, end_override=None, z_scale=1.0, warp_start=0.0, warp_end=0.0, detect_touchdown=False):
    anim = lib.load_asset("/Game/DownSlide/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    length = anim.get_play_length()
    end = min(end_override, length) if end_override is not None else length
    options = u.AnimPoseEvaluationOptions()

    samples = []
    t = 0.0
    prev_raw_yaw = None
    prev_yaw = 0.0
    touchdown = -1.0

    while True:
        pose = anim.get_anim_pose_at_time(min(length, max(0.0, t)), options)
        tf = pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD)
        p = tf.translation
        raw_yaw = tf.rotation.rotator().yaw
        if prev_raw_yaw is None:
            yaw = raw_yaw
        else:
            delta = raw_yaw - prev_raw_yaw
            while delta > 180.0:
                delta -= 360.0
            while delta < -180.0:
                delta += 360.0
            yaw = prev_yaw + delta
        prev_raw_yaw = raw_yaw
        prev_yaw = yaw

        z_val = p.z * z_scale
        if detect_touchdown and touchdown < 0.0 and t > 0.50 and p.z <= 1.0:
            touchdown = t

        s = u.DownSlideSample()
        s.set_editor_property("root", u.Vector(p.x, p.y, z_val))
        s.set_editor_property("yaw", float(yaw))
        s.set_editor_property("source_time", float(t))
        samples.append(s)

        if t >= end:
            break
        t = min(end, t + max(0.25, playback_rate(keys, t)) / 120.0)

    cancel = cancel_time(tl_name)
    motion = u.DownSlideMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("warp_start_time", float(warp_start))
    motion.set_editor_property("warp_end_time", float(warp_end))
    motion.set_editor_property("touchdown_time", float(touchdown if touchdown > 0.0 else 0.93))
    motion.set_editor_property("cancel_time", float(cancel if cancel > 0.0 else 1.105))
    u.log(
        f"DOWNSLIDE_BAKE {asset_name} ({tl_name}) samples={len(samples)} "
        f"[{samples[0].get_editor_property('source_time'):.2f}..{samples[-1].get_editor_property('source_time'):.2f}s] "
        f"yaw=[{samples[0].get_editor_property('yaw'):.1f}..{samples[-1].get_editor_property('yaw'):.1f}] "
        f"touchdown={touchdown:.2f}s cancel={cancel:.2f}s"
    )
    return motion


motions = {
    # Exact PBZ GA_SpecialMove_DownSliding timelines + Montage segment/scale values:
    # Start_Far_Run plays Segment 0 [0..1.16s], SkewWarp [0.379..0.984s], Additive Z=-50 [0.877..1.098s].
    "Start": bake_motion(
        "Hun_Knife_DownHill_IdleStart_Far", "Start_Far_Run", end_override=1.16, z_scale=1.0,
        warp_start=0.3795, warp_end=0.9838
    ),
    # LoopTwoHands: Rate 1.50x + Montage RootMotionModifier_Scale Z=1.4.
    "TwoHands": bake_motion("Hun_Knife_DownHill_Loop_TwoHands", "LoopTwoHands", z_scale=1.4),
    # TwoHandsToOneHand: Rate 1.50->1.20x.
    "Switch": bake_motion("Hun_Knife_DownHill_Loop_Switch", "TwoHandsToOneHand", z_scale=1.0),
    # LoopOneHand: Rate 1.50x + Montage RootMotionModifier_Scale Z=1.4.
    "OneHand": bake_motion("Hun_Knife_DownHill_Loop_OneHands", "LoopOneHand", z_scale=1.4),
    # End_03: Rate 1.60->1.50->0.90->1.10x, touchdown at ~0.93s, Cancel at 1.105s.
    "Land": bake_motion(
        "Hun_Knife_DownHill_Land", "End_03", end_override=2.25, z_scale=1.0, detect_touchdown=True
    ),
}

from TraversalAssets.Staging import stage
stage("DownSlide", "/Game/Traversal/DownSlide/DA_DownSlideMotion", motions=motions)
