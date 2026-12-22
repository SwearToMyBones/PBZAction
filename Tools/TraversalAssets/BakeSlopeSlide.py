"""Bake SlopeSlide motion data to the review folder only."""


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

logic_dir = project / "Reference/PBZ_Traversal/Logic/SlopeSlide"
ga_objects = {
    int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
    for f in logic_dir.glob("GA_SpecialMove_SlopeSlide.*.json")
}
timelines = {
    o["Name"]: o["Properties"]
    for o in ga_objects.values()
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


def montage_to_source(segments, mt):
    """Map Montage timeline time -> exact AnimSequence source time across multi-rate segments."""
    for start_pos, anim_start, anim_end, rate in segments:
        seg_dur = (anim_end - anim_start) / rate
        if mt <= start_pos + seg_dur + 1e-6:
            return min(anim_end, anim_start + max(0.0, mt - start_pos) * rate)
    return segments[-1][2]


def bake_montage(asset_name, tl_name, segments, mt_start, mt_end, ground_conform=1.335, cancel_t=-1.0, launch_t=2.0):
    anim = lib.load_asset("/Game/SlopeSlide/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    length = anim.get_play_length()
    options = u.AnimPoseEvaluationOptions()

    samples = []
    mt = mt_start
    while True:
        st = min(length, max(0.0, montage_to_source(segments, mt)))
        pose = anim.get_anim_pose_at_time(st, options)
        p = pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation
        s = u.SlopeSlideSample()
        s.set_editor_property("root", u.Vector(p.x, p.y, p.z))
        s.set_editor_property("source_time", float(st))
        samples.append(s)
        if mt >= mt_end:
            break
        mt = min(mt_end, mt + max(0.25, playback_rate(keys, mt)) / 120.0)

    motion = u.SlopeSlideMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("ground_conform_time", float(ground_conform))
    motion.set_editor_property("cancel_time", float(cancel_t))
    motion.set_editor_property("launch_time", float(launch_t))
    u.log(
        f"SLOPESLIDE_BAKE {asset_name} ({tl_name}) samples={len(samples)} "
        f"src=[{samples[0].get_editor_property('source_time'):.2f}..{samples[-1].get_editor_property('source_time'):.2f}s]"
    )
    return motion


# Exact PBZ Montage segments extracted from *_Montage.0.json + GA_SpecialMove_SlopeSlide timelines:
START_SEGS = [(0.0, 0.0, 1.6, 1.0), (1.6, 1.6, 3.6, 1.89)]
LOOP_SEGS = [(0.0, 0.0, 2.5833333, 1.0)]
END_RUN_SEGS = [(0.0, 0.0, 1.0, 2.0), (0.5, 1.0, 2.78, 1.0)]
END_JUMP_SEGS = [(0.0, 0.0, 2.0, 2.0), (1.0, 2.0, 3.35, 1.0)]
SLOPE_JUMP_SEGS = [(0.0, 1.85, 3.50, 1.0)]

motions = {
    # GroundEnter: snappy dive-to-crouch starting at montage_t=0.90s through 2.00s (BeginGroundConform at 1.335s).
    "GroundEnter": bake_montage("Hun_HuaSha_Start_ToJump", "GroundEnter", START_SEGS, 0.90, 2.00, ground_conform=1.335),
    # FallEnter: full airborne drop entry from montage_t=0.00s through 2.00s.
    "FallEnter": bake_montage("Hun_HuaSha_Start_ToJump", "FallEnter", START_SEGS, 0.00, 2.00, ground_conform=1.335),
    # SlidingLoop: continuous 30-deg sideways sand-surf crouch loop.
    "Loop": bake_montage("Hun_HuaSha_Loop", "SlidingLoop", LOOP_SEGS, 0.00, 2.5833, ground_conform=0.0),
    # GroundExiting: level-out crease -> stand-up full sprint (EndInteract at montage_t=1.091s => src=1.591s).
    "GroundExit": bake_montage("Hun_Huasha_End_ToRun", "GroundExiting", END_RUN_SEGS, 0.42, 2.05, cancel_t=1.591),
    # CliffLaunchExiting: final ramp push -> dramatic upward aerial launch flip at src=2.00s.
    "CliffExit": bake_montage("Hun_Huasha_End_ToJump", "CliffLaunchExiting", END_JUMP_SEGS, 0.88, 2.05, launch_t=2.00),
    # Jump: mid-slope jump-out (Seg 0 starts at 1.85s, Timeline len=0.80s => src=2.65s).
    "Jump": bake_montage("Hun_Unarmed_Jump_F_Start_Run_Rfoot_SlopeJump", "Jump", SLOPE_JUMP_SEGS, 0.00, 0.80),
}

# Warm desert sand & canyon sandstone materials
from TraversalAssets.Staging import stage
stage("SlopeSlide", "/Game/Traversal/SlopeSlide/DA_SlopeSlideMotion", motions=motions)
