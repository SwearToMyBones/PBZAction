"""Bake the ground-to-deck crossing and add its training lane without replacing existing actors."""

import json
import math
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
source = project / "Reference/PBZ_Hook/Json"
lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
folder = "/Game/Gap"
prefix = "Hun_ShaChi_Hook_Flying_"
options = u.AnimPoseEvaluationOptions()


def load_or_create(name, cls, factory):
    path = folder + "/" + name
    return (
        lib.load_asset(path)
        if lib.does_asset_exist(path)
        else tools.create_asset(name, folder, cls, factory)
    )


def segments(name):
    path = next(source.glob(prefix + name + "_Montage.0.*.json"))
    props = json.loads(path.read_text(encoding="utf-8-sig"))["Properties"]
    return props["SlotAnimTracks"][0]["AnimTrack"]["AnimSegments"]


def root(anim, t):
    pose = anim.get_anim_pose_at_time(min(t, anim.get_play_length()), options)
    pos = pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation
    return u.Vector(pos.y, -pos.x, pos.z)


def bake(parts, origin):
    names = {
        p["AnimReference"]["ObjectPath"].split("/")[-1].split(".")[0] for p in parts
    }
    assert len(names) == 1
    anim = lib.load_asset(folder + "/Animations/Manny_A_" + names.pop())
    assert anim
    begin = parts[0]["StartPos"]
    last = parts[-1]
    duration = (
        last["StartPos"]
        - begin
        + (last["AnimEndTime"] - last["AnimStartTime"]) / last["AnimPlayRate"]
    )
    offset = origin - root(anim, parts[0]["AnimStartTime"])
    samples = []
    count = math.ceil(duration * 120)
    for i in range(count + 1):
        clock = begin + duration * i / count
        part = next(p for p in reversed(parts) if p["StartPos"] <= clock)
        assert part["LoopingCount"] == 1
        t = min(
            part["AnimEndTime"],
            part["AnimStartTime"] + (clock - part["StartPos"]) * part["AnimPlayRate"],
        )
        sample = u.GapPoseSample()
        sample.set_editor_property("source_time", t)
        sample.set_editor_property("root", root(anim, t) + offset)
        samples.append(sample)
    clip = u.GapMotionClip()
    clip.set_editor_property("animation", anim)
    clip.set_editor_property("duration", duration)
    clip.set_editor_property("samples", samples)
    u.log("GAP_CLIP %s %.4f" % (anim.get_name(), duration))
    return clip, root(anim, last["AnimEndTime"]) + offset, offset


factory = u.DataAssetFactory()
factory.set_editor_property("data_asset_class", u.GapMotionProfile)
profile = load_or_create("DA_GapCrossing", u.GapMotionProfile, factory)
shot = segments("Flying_Shot")
start, pos, _ = bake(segments("Start"), u.Vector(0, 0, 0))
flight, pos, _ = bake(shot[:-1], pos)
landing, _, offset = bake(shot[-1:], pos)
# End_01 reaches the deck at about source frame 18 (60 Hz) on Manny.
contact = root(landing.get_editor_property("animation"), 0.30) + offset
assert 1100 < contact.x < 1300 and abs(contact.z) < 4, contact
for key, value in dict(
    start=start, flight=flight, landing=landing, contact_root=contact
).items():
    profile.set_editor_property(key, value)
assert lib.save_loaded_asset(profile, False)

player = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
u.get_default_object(player.generated_class()).get_editor_property(
    "gap_traversal"
).set_editor_property("profile", profile)
assert lib.save_loaded_asset(player, False)


def material(name, rgb):
    if lib.does_asset_exist(folder + "/" + name):
        return lib.load_asset(folder + "/" + name)
    mat = load_or_create(name, u.Material, u.MaterialFactoryNew())
    edit = u.MaterialEditingLibrary
    color = edit.create_material_expression(mat, u.MaterialExpressionConstant3Vector)
    color.set_editor_property("constant", u.LinearColor(*rgb, 1))
    edit.connect_material_property(color, "", u.MaterialProperty.MP_BASE_COLOR)
    edit.recompile_material(mat)
    assert lib.save_loaded_asset(mat, False)
    return mat


rock = material("M_GapStone", (0.095, 0.14, 0.14))
wood = material("M_GapTimber", (0.22, 0.105, 0.047))
pale = material("M_GapBoards", (0.39, 0.23, 0.11))
gold = material("M_GapAnchor", (1.0, 0.48, 0.045))
gold.set_editor_property("used_with_instanced_static_meshes", True)
u.MaterialEditingLibrary.recompile_material(gold)
assert lib.save_loaded_asset(gold, False)
factory = u.BlueprintFactory()
factory.set_editor_property("parent_class", u.GapTraversalPoint)
bp = load_or_create("BP_GapTraversalPoint", u.Blueprint, factory)
u.get_default_object(bp.generated_class()).get_editor_property("marker").set_material(
    0, gold
)
u.BlueprintEditorLibrary.compile_blueprint(bp)
assert lib.save_loaded_asset(bp, False)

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
if ret is None:
    ret = next(
        (a for a in actors.get_all_level_actors() if a.get_actor_label() == "Gap - Return"),
        None,
    )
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

assert levels.save_current_level()
u.log("GAP_READY")
