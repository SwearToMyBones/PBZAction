"""Build only the RopeSwing test lane from saved content."""

import unreal as u

lib = u.EditorAssetLibrary
rope_mat = lib.load_asset("/Game/RopeSwing/M_RopeHemp")
knot_mat = lib.load_asset("/Game/RopeSwing/M_RopeIron")
timber_mat = lib.load_asset("/Game/RopeSwing/M_RopeTimber")
deck_stone_mat = lib.load_asset("/Game/RopeSwing/M_RopeDeck")
lip_mat = lib.load_asset("/Game/RopeSwing/M_RopeEdge")

levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")

existing = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
ladder_bp = lib.load_asset("/Game/Ladder/BP_TrainingLadder")
wood_mat = lib.load_asset("/Game/Ladder/M_LadderWood")
deck_mat = lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre")
cube_mesh = lib.load_asset("/Engine/BasicShapes/Cube")

FOLDER = "Traversal/RopeSwing"
LANE_Y = -3000.0
DECK_W = 520.0  # Y = [-3260 .. -2740]

def spawn_box(label, loc, scale, mat, rot=None, collision=True):
    if label in existing:
        return existing[label]
    a = actors.spawn_actor_from_class(u.StaticMeshActor, loc, rot or u.Rotator())
    a.set_actor_label(label)
    a.set_folder_path(FOLDER)
    a.set_actor_scale3d(scale)
    sm = a.get_editor_property("static_mesh_component")
    sm.set_static_mesh(cube_mesh)
    if collision:
        sm.set_collision_profile_name("BlockAll")
        sm.set_collision_response_to_channel(u.CollisionChannel.ECC_CAMERA, u.CollisionResponseType.ECR_IGNORE)
    else:
        sm.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
    if mat:
        sm.set_material(0, mat)
    return a

def build_deck(name, x0, x1, top_z):
    cx = (x0 + x1) * 0.5
    lx = x1 - x0
    spawn_box(f"RopeSwing - {name} Top", u.Vector(cx, LANE_Y, top_z - 25.0), u.Vector(lx / 100.0, DECK_W / 100.0, 0.50), deck_stone_mat)
    # Two clean stone piers underneath
    for p_idx, px in enumerate((x0 + 85.0, x1 - 85.0)):
        spawn_box(f"RopeSwing - {name} Pier {p_idx + 1}", u.Vector(px, LANE_Y, (top_z - 50.0) * 0.5), u.Vector(0.85, (DECK_W - 80.0) / 100.0, (top_z - 50.0) / 100.0), deck_stone_mat)

def build_gantry_and_rope(idx, pivot_x, pivot_z, anchor_a, anchor_b, rope_len, style):
    # Cantilevered wooden crane rising on the -Y back side (Y=-3400) so the +Y camera side stays 100% open!
    post_y = LANE_Y - 400.0
    spawn_box(f"RopeSwing - Gantry Post {idx}", u.Vector(pivot_x, post_y, (pivot_z + 60.0) * 0.5), u.Vector(0.45, 0.45, (pivot_z + 60.0) / 100.0), timber_mat)
    # Horizontal boom extending from post (Y=-3400) out over the chasm center (Y=-2900)
    spawn_box(f"RopeSwing - Gantry Boom {idx}", u.Vector(pivot_x, LANE_Y - 150.0, pivot_z + 24.0), u.Vector(0.38, 5.60, 0.38), timber_mat)
    # Diagonal knee brace on the back side for realistic timber gantry silhouette
    spawn_box(
        f"RopeSwing - Gantry Brace {idx}",
        u.Vector(pivot_x, post_y + 130.0, pivot_z - 125.0),
        u.Vector(0.28, 3.20, 0.24),
        timber_mat,
        rot=u.Rotator(pitch=0.0, yaw=0.0, roll=42.0),
    )

    lbl = f"RopeSwing - Rope {idx}"
    if lbl in existing:
        return
    else:
        rope = actors.spawn_actor_from_class(u.RopeSwingActor, u.Vector(pivot_x, LANE_Y, pivot_z), u.Rotator())
        rope.set_actor_label(lbl)
        rope.set_folder_path(FOLDER)
    rope.set_editor_property("rope_length", float(rope_len))
    rope.set_editor_property("trigger_range", 420.0)
    rope.set_editor_property("preferred_style", int(style))
    rope.set_editor_property("rope_material", rope_mat)
    rope.set_editor_property("knot_material", knot_mat)
    rope.get_editor_property("anchor_a").set_world_location(anchor_a, False, False)
    rope.get_editor_property("anchor_b").set_world_location(anchor_b, False, False)

# 1. Start Ladder on the -X back of Platform A (Steps=10 => DeckHeight=762 cm, seamless access from floor)
if "RopeSwing Ladder" not in existing:
    lad = actors.spawn_actor_from_class(ladder_bp.generated_class(), u.Vector(-50.0, LANE_Y, 0.0), u.Rotator(yaw=0.0))
    lad.set_actor_label("RopeSwing Ladder")
    lad.set_folder_path(FOLDER)
    lad.set_editor_property("steps", 10)
    lad.set_editor_property("rung_spacing", 49.5)
    for prop, mat in (("rails", wood_mat), ("rungs", wood_mat), ("deck", deck_mat)):
        if mat:
            lad.get_editor_property(prop).set_material(0, mat)

# 2. Three elevated stone platforms with ochre jump-edge markers
build_deck("Deck A", 0.0, 520.0, 762.0)
spawn_box("RopeSwing - Edge A", u.Vector(512.0, LANE_Y, 762.5), u.Vector(0.16, DECK_W / 100.0, 0.02), lip_mat, collision=False)

build_deck("Deck B", 1240.0, 1840.0, 762.0)
spawn_box("RopeSwing - Edge B1", u.Vector(1248.0, LANE_Y, 762.5), u.Vector(0.16, DECK_W / 100.0, 0.02), lip_mat, collision=False)
spawn_box("RopeSwing - Edge B2", u.Vector(1832.0, LANE_Y, 762.5), u.Vector(0.16, DECK_W / 100.0, 0.02), lip_mat, collision=False)

build_deck("Deck C", 2520.0, 3160.0, 812.0)
spawn_box("RopeSwing - Edge C", u.Vector(2528.0, LANE_Y, 812.5), u.Vector(0.16, DECK_W / 100.0, 0.02), lip_mat, collision=False)

# 3. Rope 1 (StyleA = Hun_Rope_Swing_1): Deck A (X=390, Z=762) <-> Deck B (X=1370, Z=762), span=980 cm
build_gantry_and_rope(
    1,
    pivot_x=880.0,
    pivot_z=1365.0,
    anchor_a=u.Vector(390.0, LANE_Y, 762.0),
    anchor_b=u.Vector(1370.0, LANE_Y, 762.0),
    rope_len=495.0,
    style=1,
)

# 4. Rope 2 (StyleB = Hun_Rope_Swing_2): Deck B (X=1710, Z=762) <-> Deck C (X=2660, Z=812), span=950 cm, +50cm rise!
build_gantry_and_rope(
    2,
    pivot_x=2185.0,
    pivot_z=1410.0,
    anchor_a=u.Vector(1710.0, LANE_Y, 762.0),
    anchor_b=u.Vector(2660.0, LANE_Y, 812.0),
    rope_len=505.0,
    style=2,
)

if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()
u.log("ROPESWING_COURSE_READY")
