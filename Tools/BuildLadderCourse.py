"""Build the ladder motion profile and install one training ladder in the existing map."""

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
path = folder + "/DA_LadderMotion"
if lib.does_asset_exist(path):
    profile = lib.load_asset(path)
else:
    factory = u.DataAssetFactory()
    factory.set_editor_property("data_asset_class", u.LadderMotionProfile)
    profile = tools.create_asset(
        "DA_LadderMotion", folder, u.LadderMotionProfile, factory
    )
profile.set_editor_property("clips", clips)
assert lib.save_loaded_asset(profile, False)
pawn = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
u.get_default_object(pawn.generated_class()).get_editor_property(
    "ladder_traversal"
).set_editor_property("profile", profile)
assert lib.save_loaded_asset(pawn, False)

path = folder + "/BP_TrainingLadder"
if lib.does_asset_exist(path):
    bp = lib.load_asset(path)
else:
    factory = u.BlueprintFactory()
    factory.set_editor_property("parent_class", u.LadderActor)
    bp = tools.create_asset("BP_TrainingLadder", folder, u.Blueprint, factory)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    assert lib.save_loaded_asset(bp, False)
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")
placed = next(
    (
        a
        for a in actors.get_all_level_actors()
        if isinstance(a, u.LadderActor) and a.get_actor_label() == "Training Ladder"
    ),
    None,
)
training_position = u.Vector(0, 1100, 0)
if not placed:
    placed = actors.spawn_actor_from_class(
        bp.generated_class(), training_position, u.Rotator(yaw=90)
    )
    placed.set_actor_label("Training Ladder")
    placed.set_editor_property("rung_spacing", 49.5)
elif (placed.get_actor_location() - u.Vector(0, 600, 0)).length() < 1.0:
    placed.modify()
    placed.set_actor_location(training_position, False, True)
steps = placed.get_editor_property("steps")
if steps == 9 or placed.get_editor_property("rails").get_instance_count() != 2:
    placed.modify()
    placed.set_editor_property("steps", 28 if steps == 9 else steps)
# A second instance shares the same gait, rail spacing and entry rules.
long_tag = u.Name("ExtendedTrainingLadder")
extended = next((actor for actor in actors.get_all_level_actors()
                 if isinstance(actor, u.LadderActor) and long_tag in actor.tags), None)
if not extended:
    extended = actors.spawn_actor_from_class(bp.generated_class(), u.Vector(-1000, 1100, 0), u.Rotator(yaw=90))
    extended.set_actor_label("Extended Training Ladder")
    extended.set_editor_property("tags", [*extended.tags, long_tag])
    extended.set_editor_property("steps", 42)
    extended.set_editor_property("rung_spacing", placed.get_editor_property("rung_spacing"))

mode = lib.load_asset("/Game/PlumPole/Blueprints/BP_PlumPoleGameMode")
mode_defaults = u.get_default_object(mode.generated_class())
if mode_defaults.get_editor_property("hud_class") != u.PBZPlayerHUD.static_class():
    mode_defaults.set_editor_property("hud_class", u.PBZPlayerHUD.static_class())
    assert lib.save_loaded_asset(mode, False)

wood_path = folder + "/M_LadderWood"
wood = lib.load_asset(wood_path) if lib.does_asset_exist(wood_path) else None
if not wood:
    wood = tools.create_asset("M_LadderWood", folder, u.Material, u.MaterialFactoryNew())
    wood.set_editor_property("used_with_instanced_static_meshes", True)
    tint = u.MaterialEditingLibrary.create_material_expression(wood, u.MaterialExpressionConstant3Vector)
    tint.set_editor_property("constant", u.LinearColor(.105, .048, .021, 1))
    u.MaterialEditingLibrary.connect_material_property(tint, "", u.MaterialProperty.MP_BASE_COLOR)
    u.MaterialEditingLibrary.recompile_material(wood)
    assert lib.save_loaded_asset(wood, False)
deck_material = lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre")
for ladder in (placed, extended):
    for prop, mat in (("rails", wood), ("rungs", wood), ("deck", deck_material)):
        component = ladder.get_editor_property(prop)
        if component.get_material(0) != mat:
            ladder.modify()
            component.modify()
            component.set_material(0, mat)
if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()
for ladder in (placed, extended):
    u.log(f"LADDER_READY {ladder.get_actor_label()} steps={ladder.get_editor_property('steps')} at {ladder.get_actor_location()}")
