"""Build only the SideWallRun test lane from saved content."""

import unreal as u

lib = u.EditorAssetLibrary
bp_wall = lib.load_asset("/Game/SideRun/BP_SideRunWall")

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
