"""Bake Manny root trajectories and install the traversal lanes."""

import json
import sys
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()


def load_logic(folder):
    objects = {
        int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
        for f in (project / "Reference/PBZ_Traversal/Logic" / folder).glob("*.json")
    }
    timelines = {
        o["Name"]: o["Properties"]
        for o in objects.values()
        if o["Type"] == "LGATimeline"
    }
    return objects, timelines


logic_sets = {
    "Mantle": load_logic("Mantle"),
    "UpRunning": load_logic("UpRunning"),
}


def bake(name, timeline, shift, height, plant, cancel=-1, fit_hand=False, logic="Mantle"):
    suffix = "_Contact" if fit_hand else ""
    anim = lib.load_asset("/Game/Vault/Animations/Manny_A_" + name + suffix)
    assert anim, name
    objects, timelines = logic_sets[logic]
    tl = timelines[timeline] if timeline else {}
    keys = next(
        (
            c["FloatCurve"]["Keys"]
            for c in tl.get("FloatCurves", [])
            if c["CurveName"] == "Rate"
        ),
        [],
    )
    start, stop = 0.0, -1.0
    for event in tl.get("Actions", []):
        action = objects[int(event["Action"]["ObjectPath"].split(".")[-1])]
        if action["Type"] == "LGAAction_SkipSection":
            start = event["StartTime"] + event["duration"]
        if (
            action.get("Properties", {}).get("State Tag", {}).get("TagName")
            == "CharacterState.SpecialMove.Interrupt.Cancel"
        ):
            cancel = event["StartTime"]
        if action["Type"] == "LGAAction_PlayMontage" and event["StartTime"] > 0:
            stop = event["StartTime"]
    end = min(anim.get_play_length(), tl.get("SequenceLength", anim.get_play_length()))
    if name == "Hun_GASP_Run_Stop_F_Rfoot":
        end = 1.04
    options = u.AnimPoseEvaluationOptions()

    def root(time):
        pose = anim.get_anim_pose_at_time(time, options)
        return pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation

    if shift is None:
        shift = -root(0).y
    samples = []
    time = start
    while True:
        pos = root(time)
        z = max(0.0, pos.z) if logic == "UpRunning" else pos.z
        samples.append(u.Vector(pos.y + shift, z / height, time))
        if time >= end:
            break
        time = min(end, time + playback_rate(keys, time) / 120)
    track = u.WallMotion()
    for key, value in dict(
        animation=anim,
        samples=samples,
        plant_time=plant,
        cancel_time=cancel,
        stop_time=stop,
    ).items():
        track.set_editor_property(key, value)
    return track


# Face offsets in cm account for Manny's shorter reach. Heights use the retargeted root, not the source skeleton.
motions = {
    "LowStand": bake(
        "M_Neutral_Traversal_Mantle_1_0_stand_F_Lfoot_Hun",
        "Mantle_1M_Idle",
        60,
        103,
        0.4,
        fit_hand=True,
    ),
    "LowRun": bake(
        "M_Neutral_Traversal_Mantle_1_0_run_F_Lfoot_Hun",
        None,
        74,
        103,
        0.5,
        1.05,
        fit_hand=True,
    ),
    "HighStand": bake(
        "Hun_Wall_Run_Up_Low_RunStart",
        "Mantle_2M_Idle_Skip",
        -43,
        176,
        0.60,
        fit_hand=True,
    ),
    "HighRun": bake(
        "Hun_Wall_Run_Up_Low_RunStart", "Mantle_2M_Run", -43, 176, 0.60, fit_hand=True
    ),
    "UpMidStand": bake(
        "Hun_Wall_Run_Up_Middle_IdleStart",
        "Idle_Middle",
        -65,
        307.3,
        0.23,
        logic="UpRunning",
    ),
    "UpMidRun": bake(
        "Hun_Wall_Run_Up_Middle_RunStart",
        "Run_Middle",
        -65,
        307.3,
        0.90,
        logic="UpRunning",
    ),
    "UpHighStand": bake(
        "Hun_Wall_Run_Up_High_IdleStart",
        "Idle_Height",
        -72,
        614.7,
        0.18,
        logic="UpRunning",
    ),
    "UpHighRun": bake(
        "Hun_Wall_Run_Up_High_RunStart",
        "Run_Height",
        -64,
        614.7,
        0.90,
        logic="UpRunning",
    ),
    "VaultStand": bake(
        "Hun_Traversal_Hurdle_Stand_V2_Rfoot", None, -12, 103, 0.34, 0.95, fit_hand=True
    ),
    "VaultRun": bake(
        "M_Neutral_Traversal_Hurdle_1_0_run_F_V2_Rfoot_Hun",
        "Traversal_1M_RFoot_Run",
        0,
        103,
        0.85,
        fit_hand=True,
    ),
    "RunStop": bake("Hun_GASP_Run_Stop_F_Rfoot", None, None, 103, 0.01, 0),
}
pawn = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
component = u.get_default_object(pawn.generated_class()).get_editor_property(
    "wall_traversal"
)
component.set_editor_property("motions", motions)
assert lib.save_loaded_asset(pawn, False)

path = "/Game/Vault/BP_TraversalWall"
if lib.does_asset_exist(path):
    bp = lib.load_asset(path)
else:
    factory = u.BlueprintFactory()
    factory.set_editor_property("parent_class", u.StaticMeshActor)
    bp = tools.create_asset("BP_TraversalWall", "/Game/Vault", u.Blueprint, factory)
    defaults = u.get_default_object(bp.generated_class())
    defaults.set_editor_property("tags", [u.Name("TraversalWall")])
    mesh = defaults.get_editor_property("static_mesh_component")
    mesh.set_static_mesh(lib.load_asset("/Engine/BasicShapes/Cube"))
    mesh.set_collision_profile_name("BlockAll")
    mesh.set_material(0, lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre"))
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    assert lib.save_loaded_asset(bp, False)
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")
labels = {a.get_actor_label() for a in actors.get_all_level_actors()}
for label, x, depth, height in [
    ("Vault - low wall", 0, 45, 100),
    ("Mantle - low deck", 700, 640, 100),
    ("Mantle - high deck", 1400, 640, 200),
    ("Mantle - 2.5m deck", 2100, 640, 250),
    ("UpRunning - 6m high wall", 3900, 640, 600),
]:
    if label not in labels:
        wall = actors.spawn_actor_from_class(
            bp.generated_class(), u.Vector(x, -1150 - depth / 2, height / 2)
        )
        wall.set_actor_label(label)
        wall.set_actor_scale3d(u.Vector(4, depth / 100, height / 100))
if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()
u.log("WALL_READY")
