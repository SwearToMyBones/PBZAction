"""Build only the Gap test lane from saved content."""

import math
import unreal as u

lib = u.EditorAssetLibrary
rock = lib.load_asset("/Game/Gap/M_GapStone")
wood = lib.load_asset("/Game/Gap/M_GapTimber")
pale = lib.load_asset("/Game/Gap/M_GapBoards")
gold = lib.load_asset("/Game/Gap/M_GapAnchor")
bp = lib.load_asset("/Game/Gap/BP_GapTraversalPoint")

levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")
existing = {a.get_actor_label() for a in actors.get_all_level_actors()}
cube = lib.load_asset("/Engine/BasicShapes/Cube")

def place(label, cls, xyz, rotation):
    label = "Gap - " + label
    if label in existing:
        return None
    actor = actors.spawn_actor_from_class(cls, u.Vector(*xyz), rotation)
    actor.set_actor_label(label)
    actor.set_folder_path("Traversal/Gap")
    return actor

def box(name, xyz, size, mat, rotation=None, solid=True):
    a = place(name, u.StaticMeshActor, xyz, rotation or u.Rotator())
    if not a:
        return
    a.set_actor_scale3d(u.Vector(*(v / 100 for v in size)))
    mesh = a.static_mesh_component
    mesh.set_static_mesh(cube)
    mesh.set_material(0, mat)
    mesh.set_collision_profile_name("BlockAll" if solid else "NoCollision")

# Behind spawn. The sloping top surface joins the first deck at X=-1650.
angle = math.atan2(424, 1200)
box(
    "Approach",
    (-1050 - 15 * math.sin(angle), 0, 208 - 15 * math.cos(angle)),
    (math.hypot(1200, 424), 500, 30),
    rock,
    u.Rotator(pitch=math.degrees(angle), yaw=180),
)
box("Takeoff", (-2045, 0, 210), (790, 600, 420), rock)
box("Edge stripe", (-2420, 0, 420.3), (9, 598, 0.5), gold, solid=False)
box("Landing", (-3930, 0, 320), (1100, 650, 40), wood)
for i in range(22):
    box(
        "Board %02d" % i,
        (-3405 - 50 * i, 0, 340),
        (48, 650 - (i * 13) % 17, 1),
        pale if i % 3 else wood,
        solid=False,
    )
for x in (-3420, -3900, -4420):
    for y in (-275, 275):
        box("Pier %d %d" % (x, y), (x, y, 150), (48, 48, 300), rock)
box("Anchor post", (-3399, -135, 398), (35, 35, 116), wood)
box("Anchor bracket", (-3373, -135, 424), (32, 9, 9), gold, solid=False)
box("Anchor cap", (-3399, -135, 458), (40, 40, 8), gold, solid=False)
place("Crossing", bp.generated_class(), (-2350, 0, 420), u.Rotator(yaw=180))

# Return grapple point: Wood Landing deck (Z=340) -> Green Stone Takeoff deck (Z=420, +80 cm uphill).
box("Return stripe", (-3400, 0, 340.6), (9, 598, 0.5), gold, solid=False)
box("Return post", (-2421, 135, 478), (35, 35, 116), wood)
box("Return bracket", (-2447, 135, 504), (32, 9, 9), gold, solid=False)
box("Return cap", (-2421, 135, 538), (40, 40, 8), gold, solid=False)
ret = place("Return", bp.generated_class(), (-3470, 0, 340), u.Rotator(yaw=0))
if ret is not None:
    ret.get_editor_property("land_area").set_relative_location(u.Vector(1220, 0, 80), False, False)
    ret.get_editor_property("grab_point").set_relative_location(u.Vector(1010, 135, 190), False, False)
    u.log(
        "GAP_RETURN_PLACED origin=%s grab=%s land=%s"
        % (
            ret.get_actor_location(),
            ret.get_editor_property("grab_point").get_world_location(),
            ret.get_editor_property("land_area").get_world_location(),
        )
    )

if u.EditorLoadingAndSavingUtils.get_dirty_map_packages():
    assert levels.save_current_level()
u.log("GAP_READY")
