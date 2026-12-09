"""Bake PBZ RopeSwing (StyleA / StyleB) 120Hz trajectories and build the 2-rope chasm course in L_TraversalTest."""

import json
import sys
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

logic_dir = project / "Reference/PBZ_Traversal/Logic/RopeSwing"
objects = {
    int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
    for f in logic_dir.glob("GA_ASM_RopeSwing.*.json")
}
timelines = {
    o["Name"]: o["Properties"]
    for o in objects.values()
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


def find_event_time(tl_name, tag_suffix):
    tl = timelines[tl_name]
    for ev in tl.get("Actions", []):
        ref = ev.get("Action", {}).get("ObjectPath", "")
        if "." not in ref:
            continue
        act = objects.get(int(ref.rsplit(".", 1)[1]))
        if not act:
            continue
        props = act.get("Properties", {})
        for key in ("Event Tag", "State Tag"):
            tn = props.get(key, {}).get("TagName", "")
            if tn.endswith(tag_suffix):
                return float(ev["StartTime"])
    return -1.0


def skip_end(tl_name):
    tl = timelines[tl_name]
    for ev in tl.get("Actions", []):
        ref = ev.get("Action", {}).get("ObjectPath", "")
        if "." not in ref:
            continue
        act = objects.get(int(ref.rsplit(".", 1)[1]))
        if act and act.get("Type") == "LGAAction_SkipSection":
            return float(ev["StartTime"] + ev.get("duration", 0.0))
    return 0.0


def bake_swing(asset_name, tl_name, end_t, touchdown_t):
    anim = lib.load_asset("/Game/RopeSwing/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    length = anim.get_play_length()
    t_start = skip_end(tl_name)
    t_end = min(end_t, length)
    options = u.AnimPoseEvaluationOptions()

    samples = []
    t = t_start
    while True:
        pose = anim.get_anim_pose_at_time(min(length, max(0.0, t)), options)
        p = pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation
        s = u.RopeSwingSample()
        s.set_editor_property("root", u.Vector(p.x, p.y, p.z))
        s.set_editor_property("source_time", float(t))
        samples.append(s)
        if t >= t_end:
            break
        t = min(t_end, t + max(0.25, playback_rate(keys, t)) / 120.0)

    grab_t = find_event_time(tl_name, "RopeSwing.Grab")
    rel_t = find_event_time(tl_name, "RopeSwing.Release")
    cancel_t = find_event_time(tl_name, "Interrupt.Cancel")

    motion = u.RopeSwingMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("grab_time", grab_t)
    motion.set_editor_property("release_time", rel_t)
    motion.set_editor_property("touchdown_time", float(touchdown_t))
    motion.set_editor_property("cancel_time", cancel_t)
    u.log(
        f"ROPESWING_BAKE {asset_name} ({tl_name}) samples={len(samples)} "
        f"[{t_start:.2f}..{t_end:.2f}s] grab={grab_t:.2f}s rel={rel_t:.2f}s land={touchdown_t:.2f}s cancel={cancel_t:.2f}s"
    )
    return motion


motions = {
    "StyleA": bake_swing("Hun_Rope_Swing_1", "StyleA", end_t=4.85, touchdown_t=3.85),
    "StyleB": bake_swing("Hun_Rope_Swing_2", "StyleB", end_t=4.95, touchdown_t=3.85),
}

# Create crisp materials: braided hemp rope, iron anchor/knot, weathered timber gantry, dark stone decks.
lib.make_directory("/Game/RopeSwing")


def make_mat(name, color, roughness, metallic=0.0):
    path = f"/Game/RopeSwing/{name}"
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    mat = tools.create_asset(name, "/Game/RopeSwing", u.Material, u.MaterialFactoryNew())
    c = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant3Vector)
    c.set_editor_property("constant", u.LinearColor(*color, 1.0))
    u.MaterialEditingLibrary.connect_material_property(c, "", u.MaterialProperty.MP_BASE_COLOR)
    r = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant)
    r.set_editor_property("r", roughness)
    u.MaterialEditingLibrary.connect_material_property(r, "", u.MaterialProperty.MP_ROUGHNESS)
    if metallic > 0.0:
        m = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant)
        m.set_editor_property("r", metallic)
        u.MaterialEditingLibrary.connect_material_property(m, "", u.MaterialProperty.MP_METALLIC)
    u.MaterialEditingLibrary.recompile_material(mat)
    assert lib.save_loaded_asset(mat, False)
    return mat


rope_mat = make_mat("M_RopeHemp", (0.58, 0.42, 0.22), 0.90, 0.0)
knot_mat = make_mat("M_RopeIron", (0.14, 0.13, 0.13), 0.45, 0.80)
timber_mat = make_mat("M_RopeTimber", (0.24, 0.16, 0.10), 0.82, 0.0)
deck_stone_mat = make_mat("M_RopeDeck", (0.22, 0.24, 0.26), 0.80, 0.05)
lip_mat = make_mat("M_RopeEdge", (0.62, 0.40, 0.14), 0.65, 0.05)

# Save baked RopeSwing motions onto BP_PBZPlayerCharacter.
pawn = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
comp = u.get_default_object(pawn.generated_class()).get_editor_property("rope_swing")
comp.set_editor_property("motions", motions)
assert lib.save_loaded_asset(pawn, False)

# Build the 3-Platform + 2-Rope Chasm Swing Course in /Game/Traversal/Maps/L_TraversalTest at Y=-3000.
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
        a = existing[label]
        a.set_actor_location_and_rotation(loc, rot or u.Rotator(), False, False)
        a.set_actor_scale3d(scale)
        return a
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
        rope = existing[lbl]
        rope.set_actor_location(u.Vector(pivot_x, LANE_Y, pivot_z), False, False)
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

assert levels.save_current_level()
u.log("ROPESWING_COURSE_READY")
