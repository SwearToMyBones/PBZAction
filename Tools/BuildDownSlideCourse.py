"""Build only the DownSlide test lane from saved content."""

import math
import unreal as u

lib = u.EditorAssetLibrary
cliff_mat = lib.load_asset("/Game/DownSlide/M_DownSlideCliff")
strata_mat = lib.load_asset("/Game/DownSlide/M_DownSlideStrata")
mesa_mat = lib.load_asset("/Game/DownSlide/M_DownSlideMesa")
lip_mat = lib.load_asset("/Game/DownSlide/M_DownSlideLip")
bp_wall = lib.load_asset("/Game/DownSlide/BP_DownSlideWall")

levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")

existing = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
ladder_bp = lib.load_asset("/Game/Ladder/BP_TrainingLadder")
wood_mat = lib.load_asset("/Game/Ladder/M_LadderWood")
deck_mat = lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre")
cube_mesh = lib.load_asset("/Engine/BasicShapes/Cube")

FOLDER = "Traversal/DownSlide"
BASE_X = 3400.0
WIDTH = 624.0
STEPS = 32
RUNG = 49.5
SUMMIT_Z = 72.0 + STEPS * RUNG + 195.0  # 1851.0 cm (exact ALadderActor::DeckHeight)
SLOPE_DEG = 12.0  # 78-deg steep cliff slope (12 deg tilt from vertical)
RAD = math.radians(SLOPE_DEG)
COS_A = math.cos(RAD)
SIN_A = math.sin(RAD)

def spawn_box(label, loc, scale, mat, rot=None):
    if label in existing:
        return existing[label]
    a = actors.spawn_actor_from_class(u.StaticMeshActor, loc, rot or u.Rotator())
    a.set_actor_label(label)
    a.set_folder_path(FOLDER)
    a.set_actor_scale3d(scale)
    sm = a.get_editor_property("static_mesh_component")
    sm.set_static_mesh(cube_mesh)
    sm.set_collision_profile_name("BlockAll")
    sm.set_collision_response_to_channel(u.CollisionChannel.ECC_CAMERA, u.CollisionResponseType.ECR_IGNORE)
    if mat:
        sm.set_material(0, mat)
    return a

# 1. Back Ladder up to the 18.51m Summit Deck (Deck X=[3088..3712], Y=[1103..1727], Z=1851)
if "DownSlide Ladder" not in existing:
    lad = actors.spawn_actor_from_class(ladder_bp.generated_class(), u.Vector(BASE_X, 1100.0, 0.0), u.Rotator(yaw=90.0))
    lad.set_actor_label("DownSlide Ladder")
    lad.set_folder_path(FOLDER)
    lad.set_editor_property("steps", STEPS)
    lad.set_editor_property("rung_spacing", RUNG)
    for prop, mat in (("rails", wood_mat), ("rungs", wood_mat), ("deck", deck_mat)):
        if mat:
            lad.get_editor_property(prop).set_material(0, mat)

# 2. Solid Summit Mesa extending forward from ladder deck to cliff lip (Y=[1727..2250], Z=[0..1851])
spawn_box(
    "DownSlide - Summit Mesa",
    u.Vector(BASE_X, 1988.5, SUMMIT_Z * 0.5),
    u.Vector(WIDTH / 100.0, 5.23, SUMMIT_Z / 100.0),
    mesa_mat,
)

# 3. Ochre Cliff-Lip Warning Stripe right on top edge (Y=[2234..2250], Z=1851.5)
spawn_box(
    "DownSlide - Edge Stripe",
    u.Vector(BASE_X, 2242.0, SUMMIT_Z + 0.5),
    u.Vector(WIDTH / 100.0, 0.16, 0.02),
    lip_mat,
)

# 4. Main 78-deg Steep Rock Slope (BP_DownSlideWall, tag DownSlideWall)
# Top lip: (3400, 2250, 1851), Bottom base: (3400, 2250 + 1851*tan(12 deg) = 2643.44, 0)
if "DownSlide - Cliff Slope" not in existing:
    slope_len = SUMMIT_Z / COS_A
    thick = 80.0
    half_thick = thick * 0.5
    top_y = 2250.0
    bot_y = top_y + SUMMIT_Z * math.tan(RAD)
    mid_y = (top_y + bot_y) * 0.5
    mid_z = SUMMIT_Z * 0.5
    # With Rotator(pitch=12, yaw=90): Local +X (normal) = (0, cos12, sin12), Local +Z (up) = (0, -sin12, cos12)
    center = u.Vector(BASE_X, mid_y - COS_A * half_thick, mid_z - SIN_A * half_thick)
    slope = actors.spawn_actor_from_class(
        bp_wall.generated_class(), center, u.Rotator(pitch=SLOPE_DEG, yaw=90.0, roll=0.0)
    )
    slope.set_actor_label("DownSlide - Cliff Slope")
    slope.set_folder_path(FOLDER)
    slope.set_actor_scale3d(u.Vector(thick / 100.0, WIDTH / 100.0, slope_len / 100.0))

# 5. Stepped rock buttress filling underneath the 78-deg slope so the cliff reads as solid rock from side angles.
for idx, (z_top, y_back_front) in enumerate([(1300.0, (2250.0, 2340.0)), (820.0, (2250.0, 2440.0)), (380.0, (2250.0, 2535.0))]):
    y0, y1 = y_back_front
    spawn_box(
        f"DownSlide - Rock Buttress {idx + 1}",
        u.Vector(BASE_X, (y0 + y1) * 0.5, z_top * 0.5),
        u.Vector((WIDTH - 6.0) / 100.0, (y1 - y0) / 100.0, z_top / 100.0),
        mesa_mat,
    )

# 6. Flush non-colliding stone strata ribs across the 78-deg slope every 220 cm so descent speed reads crisply!
for idx, s_dist in enumerate(range(220, int(SUMMIT_Z / COS_A) - 80, 220)):
    lbl = f"DownSlide - Rock Strata {idx + 1}"
    if lbl not in existing:
        top_y = 2250.0
        # Position flush on slope face (protruding only 1.5 cm, NoCollision so zero interaction with capsule!)
        rib_y = top_y + s_dist * SIN_A + 0.5 * COS_A
        rib_z = SUMMIT_Z - s_dist * COS_A + 0.5 * SIN_A
        rib = actors.spawn_actor_from_class(
            u.StaticMeshActor,
            u.Vector(BASE_X, rib_y, rib_z),
            u.Rotator(pitch=SLOPE_DEG, yaw=90.0, roll=0.0),
        )
        rib.set_actor_label(lbl)
        rib.set_folder_path(FOLDER)
        rib.set_actor_scale3d(u.Vector(0.03, (WIDTH + 2.0) / 100.0, 0.24))
        sm = rib.get_editor_property("static_mesh_component")
        sm.set_static_mesh(cube_mesh)
        sm.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
        sm.set_material(0, strata_mat)

# ==============================================================================
# ROUTE 2: Opposite High Takeoff Deck -> 3.5m Chasm 360-deg Leap -> 90-deg Sheer Vertical Cliff
# Placed cleanly at X=4800 beside Route 1 (776 cm open separation, zero overlap).
# ==============================================================================
R2_FOLDER = "Traversal/DownSlideRoute2"
R2_X = 4800.0
R2_STEPS = 28
R2_DECK_Z = 72.0 + R2_STEPS * RUNG + 195.0  # 1653.0 cm (exact ALadderActor::DeckHeight)
R2_CLIFF_H = 2060.0  # 20.6m sheer vertical monolith (rises 4.07m above takeoff deck!)
R2_CLIFF_FACE_Y = 2410.0  # 350 cm open chasm from takeoff lip (Y=2060) to sheer cliff face (Y=2410)
R2_CLIFF_THICK = 220.0

def spawn_r2_box(label, loc, scale, mat, rot=None, collision=True):
    if label in existing:
        return existing[label]
    a = actors.spawn_actor_from_class(u.StaticMeshActor, loc, rot or u.Rotator())
    a.set_actor_label(label)
    a.set_folder_path(R2_FOLDER)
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

# R2-1. Back Ladder onto the 16.53m Opposite Takeoff Platform (Deck Y=[1103..1727], Z=1653)
if "DownSlide R2 Ladder" not in existing:
    lad2 = actors.spawn_actor_from_class(
        ladder_bp.generated_class(), u.Vector(R2_X, 1100.0, 0.0), u.Rotator(yaw=90.0)
    )
    lad2.set_actor_label("DownSlide R2 Ladder")
    lad2.set_folder_path(R2_FOLDER)
    lad2.set_editor_property("steps", R2_STEPS)
    lad2.set_editor_property("rung_spacing", RUNG)
    for prop, mat in (("rails", wood_mat), ("rungs", wood_mat), ("deck", deck_mat)):
        if mat:
            lad2.get_editor_property(prop).set_material(0, mat)

# R2-2. Cantilevered Takeoff Platform (Y=[1727..2060], Z=[1603..1653]) with piers set back at Y=1800
# so ground-level courtyard Y=[1860..2410] stays 100% open for the bottom 180-deg kick-off landing!
spawn_r2_box(
    "DownSlide R2 - Takeoff Deck",
    u.Vector(R2_X, 1893.5, R2_DECK_Z - 25.0),
    u.Vector(WIDTH / 100.0, 3.33, 0.50),
    mesa_mat,
)
spawn_r2_box(
    "DownSlide R2 - Takeoff Lip",
    u.Vector(R2_X, 2052.0, R2_DECK_Z + 0.5),
    u.Vector(WIDTH / 100.0, 0.16, 0.02),
    lip_mat,
)
for side_idx, px in enumerate((R2_X - 245.0, R2_X + 245.0)):
    spawn_r2_box(
        f"DownSlide R2 - Pier {side_idx + 1}",
        u.Vector(px, 1800.0, (R2_DECK_Z - 50.0) * 0.5),
        u.Vector(0.75, 0.90, (R2_DECK_Z - 50.0) / 100.0),
        mesa_mat,
    )

# R2-3. Main 90-deg Sheer Vertical Cliff Face (BP_DownSlideWall, tag DownSlideWall)
# Facing -Y toward the Takeoff Deck (Yaw=-90 => Local +X = -Y outward normal, Local +Y = +X width)
if "DownSlide R2 - Sheer Cliff" not in existing:
    cliff = actors.spawn_actor_from_class(
        bp_wall.generated_class(),
        u.Vector(R2_X, R2_CLIFF_FACE_Y + R2_CLIFF_THICK * 0.5, R2_CLIFF_H * 0.5),
        u.Rotator(pitch=0.0, yaw=-90.0, roll=0.0),
    )
    cliff.set_actor_label("DownSlide R2 - Sheer Cliff")
    cliff.set_folder_path(R2_FOLDER)
    cliff.set_actor_scale3d(u.Vector(R2_CLIFF_THICK / 100.0, WIDTH / 100.0, R2_CLIFF_H / 100.0))

# R2-4. Ochre crest marker + flush horizontal rock strata on the sheer -Y face (Y=2409.5, NoCollision)
spawn_r2_box(
    "DownSlide R2 - Cliff Crest",
    u.Vector(R2_X, R2_CLIFF_FACE_Y + 12.0, R2_CLIFF_H + 1.0),
    u.Vector(WIDTH / 100.0, 0.24, 0.04),
    lip_mat,
    collision=False,
)
for idx, z_pos in enumerate(range(220, int(R2_CLIFF_H) - 100, 220)):
    spawn_r2_box(
        f"DownSlide R2 - Rock Strata {idx + 1}",
        u.Vector(R2_X, R2_CLIFF_FACE_Y - 0.5, float(z_pos)),
        u.Vector((WIDTH + 2.0) / 100.0, 0.03, 0.24),
        strata_mat,
        collision=False,
    )

if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()

u.log("DOWNSLIDE_COURSE_READY")
