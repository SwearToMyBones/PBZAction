"""Bake PBZ SideRunning 60fps trajectories and build the Ladder -> Left Wall -> Right Wall -> Deck course."""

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

pawn = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
comp = u.get_default_object(pawn.generated_class()).get_editor_property("side_wall_run")
comp.set_editor_property("motions", motions)
assert lib.save_loaded_asset(pawn, False)

# Create distinct dark slate material for SideRun walls so they visually stand out from ochre climb walls.
lib.make_directory("/Game/SideRun")
mat_path = "/Game/SideRun/M_SideRunWall"
if lib.does_asset_exist(mat_path):
    wall_mat = lib.load_asset(mat_path)
else:
    wall_mat = tools.create_asset("M_SideRunWall", "/Game/SideRun", u.Material, u.MaterialFactoryNew())
    tint = u.MaterialEditingLibrary.create_material_expression(wall_mat, u.MaterialExpressionConstant3Vector)
    tint.set_editor_property("constant", u.LinearColor(0.14, 0.22, 0.30, 1.0))
    u.MaterialEditingLibrary.connect_material_property(tint, "", u.MaterialProperty.MP_BASE_COLOR)
    rough = u.MaterialEditingLibrary.create_material_expression(wall_mat, u.MaterialExpressionConstant)
    rough.set_editor_property("r", 0.65)
    u.MaterialEditingLibrary.connect_material_property(rough, "", u.MaterialProperty.MP_ROUGHNESS)
    u.MaterialEditingLibrary.recompile_material(wall_mat)
    assert lib.save_loaded_asset(wall_mat, False)

# Create BP_SideRunWall (StaticMeshActor blueprint with tag "SideRunWall")
bp_path = "/Game/SideRun/BP_SideRunWall"
if lib.does_asset_exist(bp_path):
    bp_wall = lib.load_asset(bp_path)
else:
    factory = u.BlueprintFactory()
    factory.set_editor_property("parent_class", u.StaticMeshActor)
    bp_wall = tools.create_asset("BP_SideRunWall", "/Game/SideRun", u.Blueprint, factory)
    defaults = u.get_default_object(bp_wall.generated_class())
    defaults.set_editor_property("tags", [u.Name("SideRunWall")])
    mesh = defaults.get_editor_property("static_mesh_component")
    mesh.set_static_mesh(lib.load_asset("/Engine/BasicShapes/Cube"))
    mesh.set_collision_profile_name("BlockAll")
    mesh.set_collision_response_to_channel(u.CollisionChannel.ECC_CAMERA, u.CollisionResponseType.ECR_IGNORE)
    mesh.set_material(0, wall_mat)
    u.BlueprintEditorLibrary.compile_blueprint(bp_wall)
    assert lib.save_loaded_asset(bp_wall, False)

# Build the level course in L_TraversalTest (preserving all existing actors!)
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")

existing = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
ladder_bp = lib.load_asset("/Game/Ladder/BP_TrainingLadder")
wood_mat = lib.load_asset("/Game/Ladder/M_LadderWood")
deck_mat = lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre")
cube_mesh = lib.load_asset("/Engine/BasicShapes/Cube")

# 1. Start Ladder -> High Start Platform (Steps=10 => DeckHeight = 762 cm, Deck X=[1188,1812], Y=[1103,1727])
if "SideRun Ladder" not in existing:
    lad = actors.spawn_actor_from_class(ladder_bp.generated_class(), u.Vector(1500, 1100, 0), u.Rotator(yaw=90))
    lad.set_actor_label("SideRun Ladder")
    lad.set_editor_property("steps", 10)
    lad.set_editor_property("rung_spacing", 49.5)
    for prop, mat in (("rails", wood_mat), ("rungs", wood_mat), ("deck", deck_mat)):
        if mat:
            lad.get_editor_property(prop).set_material(0, mat)

# 2. Wall #1: Left Wall (when facing +Y in UE, Left = +X => face at X=1650, span Y=[1680,2880], Z=[660,1080])
if "SideRun - Left Wall" not in existing:
    w_l = actors.spawn_actor_from_class(bp_wall.generated_class(), u.Vector(1680, 2280, 870))
    w_l.set_actor_label("SideRun - Left Wall")
    w_l.set_actor_scale3d(u.Vector(0.6, 12.0, 4.2))

# 3. Wall #2: Right Wall further ahead (Right = -X => face at X=1290, 360cm chasm, span Y=[2450,3650], Z=[660,1080])
if "SideRun - Right Wall" not in existing:
    w_r = actors.spawn_actor_from_class(bp_wall.generated_class(), u.Vector(1260, 3050, 870))
    w_r.set_actor_label("SideRun - Right Wall")
    w_r.set_actor_scale3d(u.Vector(0.6, 12.0, 4.2))

# 4. Destination High Platform (Top Z=762cm, X=[1100,1900], Y=[3780,4580])
if "SideRun - Destination Deck" not in existing:
    deck = actors.spawn_actor_from_class(u.StaticMeshActor, u.Vector(1500, 4180, 732))
    deck.set_actor_label("SideRun - Destination Deck")
    deck.set_actor_scale3d(u.Vector(8.0, 8.0, 0.6))
    sm = deck.get_editor_property("static_mesh_component")
    sm.set_static_mesh(cube_mesh)
    sm.set_collision_profile_name("BlockAll")
    if deck_mat:
        sm.set_material(0, deck_mat)

if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()

u.log("SIDERUN_COURSE_READY")
