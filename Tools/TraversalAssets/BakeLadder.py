"""Bake Ladder motion data to the review folder only."""


import json
import math
import struct
import sys
from pathlib import Path

import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

source = project / "Reference/PBZ_Traversal"
lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
folder = "/Game/Ladder"
montages = {}
for directory in (source / "Json", source / "Logic/ClimbLadderMontages"):
    for f in directory.glob("*.json"):
        obj = json.loads(f.read_text(encoding="utf-8-sig"))
        if obj["Type"] == "AnimMontage":
            montages[obj["Name"]] = obj["Properties"]
ladder_objects = {}
timelines = {}
for f in (source / "Logic/ClimLadder").glob("*.json"):
    obj = json.loads(f.read_text(encoding="utf-8-sig"))
    ladder_objects[int(f.name.split(".")[1])] = obj
    if obj["Type"] == "LGATimeline":
        timelines[obj["Name"]] = obj["Properties"]


def ability_object(reference):
    index = int(reference["ObjectPath"].rsplit(".", 1)[-1])
    return ladder_objects[index]


def source_root(name):
    data = (source / "Ladder" / (name + ".psa")).read_bytes()
    offset = 0
    while offset < len(data):
        tag, _, stride, count = struct.unpack_from("<20siii", data, offset)
        offset += 32
        if tag.startswith(b"BONENAMES"):
            bones = count
        if tag.startswith(b"ANIMKEYS"):
            return [
                struct.unpack_from("<7f", data, offset + i * bones * stride)
                for i in range(count // bones)
            ]
        offset += count * stride
    raise ValueError(name)


def bake(montage, timeline=None, phase=None):
    m = montages[montage]
    (seg,) = m["SlotAnimTracks"][0]["AnimTrack"]["AnimSegments"]
    name = seg["AnimReference"]["ObjectName"].split("'")[1]
    tl = timelines[timeline] if timeline else {}
    clip = u.LadderMotionClip()
    anim = lib.load_asset("/Game/Ladder/Animations/Manny_A_" + name)
    assert anim
    clip.set_editor_property("animation", anim)
    start = tl.get("StartTimeSeconds", 0.0)
    end = min(tl.get("SequenceLength", m["SequenceLength"]), m["SequenceLength"])
    if phase is not None:
        # The two catches of Up_Fast_2 occur on opposite hands, half a cycle apart.
        middle = (start + end) * .5
        start, end = (start, middle) if phase == 0 else (middle, end)
    keys = next(
        (
            c["FloatCurve"]["Keys"]
            for c in tl.get("FloatCurves", [])
            if c["CurveName"] == "Rate"
        ),
        [],
    )
    roots = source_root(name)
    fps = (len(roots) - 1) / anim.get_play_length()

    def sample(montage_time):
        t = min(
            seg["AnimEndTime"],
            seg["AnimStartTime"] + montage_time * seg["AnimPlayRate"],
        )
        index = min(t * fps, len(roots) - 1)
        k = min(int(index), len(roots) - 2)
        x, y, z, qx, qy, qz, qw = [
            a + (b - a) * (index - k) for a, b in zip(roots[k], roots[k + 1])
        ]
        yaw = math.degrees(
            math.atan2(2 * (-qw * qz - qx * qy), 1 - 2 * (qy * qy + qz * qz))
        )
        return -y, z, yaw, t

    # Integrate the source Rate curve, then resample on a uniform wall clock.
    from bisect import bisect_right

    n = max(1, math.ceil((end - start) * 480))
    dt = (end - start) / n
    clock = [0.0]
    for i in range(n):
        clock.append(clock[-1] + dt / playback_rate(keys, start + (i + 0.5) * dt))
    head, tail = sample(start), sample(end)
    fwd, rise = tail[0] - head[0], tail[1] - head[1]
    landing_warp = None
    if timeline in ("End_Up_1", "End_Down_1"):
        for event in tl["Actions"]:
            action = ability_object(event["Action"])
            props = action.get("Properties", {})
            if props.get("State Tag", {}).get("TagName") == "CharacterState.SpecialMove.Interrupt.Cancel":
                clip.set_editor_property("cancel_time", sample(event["StartTime"])[3])
            if action["Type"] == "LGAAction_MotionWarping":
                modifier = ability_object(props["RootMotionModifier"])["Properties"]
                if modifier["WarpTargetName"] == "BottomToTopEnd":
                    begin = event["StartTime"]
                    finish = begin + event["duration"]
                    remaining = (tail[0] - sample(finish)[0]) / fwd
                    landing_warp = (begin, finish, remaining)
        if timeline == "End_Up_1" and not landing_warp:
            raise ValueError("Missing deck landing warp")
    count = max(1, math.ceil(clock[-1] * 120))
    samples = []
    prev_yaw = head[2]
    for i in range(count + 1):
        game = clock[-1] * i / count
        k = max(0, min(n - 1, bisect_right(clock, game) - 1))
        original = start + dt * (k + (game - clock[k]) / (clock[k + 1] - clock[k]))
        x, z, yaw, t = sample(original)
        yaw = prev_yaw + (yaw - prev_yaw + 180) % 360 - 180
        prev_yaw = yaw
        forward = (x - head[0]) / fwd if abs(fwd) > 0.1 else i / count
        if landing_warp:
            begin, finish, remaining = landing_warp
            alpha = max(0., min(1., (original - begin) / (finish - begin)))
            forward += alpha * remaining
        samples.append(
            u.Vector4(
                forward,
                (z - head[1]) / rise if abs(rise) > 0.1 else i / count,
                yaw,
                t,
            )
        )
    if timeline and timeline.startswith("Start_BottomBack_"):
        for event in tl["Actions"]:
            action = ability_object(event["Action"])
            if action["Type"] != "LGAAction_MotionWarping":
                continue
            modifier = ability_object(action["Properties"]["RootMotionModifier"])["Properties"]
            if modifier["WarpTargetName"].endswith("Finish"):
                assert seg["AnimStartTime"] == 0 and seg["AnimPlayRate"] == 1
                warp_start = event["StartTime"]
                clip.set_editor_property(
                    "finish_window", u.Vector2D(warp_start, warp_start + event["duration"])
                )
                break
        else:
            raise ValueError(f"No finishing warp in {timeline}")
    pose = anim.get_anim_pose_at_time(samples[-1].w, u.AnimPoseEvaluationOptions())
    space = u.AnimPoseSpaces.WORLD
    left = pose.get_bone_pose("hand_l", space).translation.z
    right = pose.get_bone_pose("hand_r", space).translation.z
    clip.set_editor_property("left_high_at_end", left > right)
    for prop, value in dict(
        samples=samples,
        duration=clock[-1],
        source_rise=rise,
        blend_in=m.get("BlendIn", {}).get("BlendTime", 0.25),
        blend_out=m.get("BlendOut", {}).get("BlendTime", 0.25),
    ).items():
        clip.set_editor_property(prop, value)
    u.log(f"LADDER_CLIP {montage} {name} {clock[-1]:.3f}s")
    return clip


definitions = {
    "EnterBottom": ("AM_Hun_Climb_Start_01", "Start_BottomFront"),
    "EnterTop": ("Hun_Ladder_StartClimb_2_Top_Montage", "Start_Top"),
    "IdleL": ("AM_Hun_Climb_Right_Idle",),
    "IdleR": ("AM_Hun_Climb_Left_Idle",),
    "ExitTopL": ("AM_Hun_Climb_L_Top", "End_Up_1"),
    "ExitTopR": ("AM_Hun_Climb_R_Top", "End_Up_1"),
    "ExitBottom": ("AM_Hun_Climb_R_JumpOut", "End_Down_1"),
    "FastUpL": ("Hun_Ladder_Up_Fast_2_Montage", "Loop_Up_1", 0),
    "FastUpR": ("Hun_Ladder_Up_Fast_2_Montage", "Loop_Up_1", 1),
    "FastDown": ("AM_Hun_Climb_Down_Fast", "Loop_Down_1"),
}
# Read the child ability's effective overrides, including its empty Front cycle table.
settings = next(
    obj for obj in ladder_objects.values()
    if obj["Name"] == "Default__GA_SpecialMove_ClimLadder_C"
)
for direction in settings["Properties"]["ClimLadderSettings"]["DirectionTimelineSettings"]["DirectionSettings"]:
    if direction["Direction"].endswith("::Front"):
        continue
    start_settings = direction["Start"]
    for tl_name in [start_settings["DefaultTimelineName"]] + [
        v["Value"] for v in start_settings["TagToTimelineNameTable"]
        if v["Key"]["TagName"] == "CharacterState.Locomotion.State.Cycle"
    ]:
        for event in timelines[tl_name]["Actions"]:
            action = ability_object(event["Action"])
            if action["Type"] == "LGAAction_PlayMontage":
                montage = action["Properties"]["MontageToPlay"]["ObjectName"].split("'")[1]
                definitions[tl_name] = (montage, tl_name)
                break
        else:
            raise ValueError(f"No entry montage in {tl_name}")
clips = {key: bake(*value) for key, value in definitions.items()}
from TraversalAssets.Staging import stage
stage("Ladder", "/Game/Ladder/DA_LadderMotion", clips=clips)
