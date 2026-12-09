"""Bake PBZ SlopeSlide (Hun_HuaSha_*) 120Hz trajectories and build both sand-slide courses in L_TraversalTest."""

import json
import math
import sys
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
sys.path.insert(0, str(project / "Tools"))
from TraversalTiming import playback_rate

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()

logic_dir = project / "Reference/PBZ_Traversal/Logic/SlopeSlide"
ga_objects = {
    int(f.name.split(".")[1]): json.loads(f.read_text(encoding="utf-8-sig"))
    for f in logic_dir.glob("GA_SpecialMove_SlopeSlide.*.json")
}
timelines = {
    o["Name"]: o["Properties"]
    for o in ga_objects.values()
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


def montage_to_source(segments, mt):
    """Map Montage timeline time -> exact AnimSequence source time across multi-rate segments."""
    for start_pos, anim_start, anim_end, rate in segments:
        seg_dur = (anim_end - anim_start) / rate
        if mt <= start_pos + seg_dur + 1e-6:
            return min(anim_end, anim_start + max(0.0, mt - start_pos) * rate)
    return segments[-1][2]


def bake_montage(asset_name, tl_name, segments, mt_start, mt_end, ground_conform=1.335, cancel_t=-1.0, launch_t=2.0):
    anim = lib.load_asset("/Game/SlopeSlide/Animations/Manny_A_" + asset_name)
    assert anim, asset_name
    keys = rate_keys(tl_name)
    length = anim.get_play_length()
    options = u.AnimPoseEvaluationOptions()

    samples = []
    mt = mt_start
    while True:
        st = min(length, max(0.0, montage_to_source(segments, mt)))
        pose = anim.get_anim_pose_at_time(st, options)
        p = pose.get_bone_pose("root", u.AnimPoseSpaces.WORLD).translation
        s = u.SlopeSlideSample()
        s.set_editor_property("root", u.Vector(p.x, p.y, p.z))
        s.set_editor_property("source_time", float(st))
        samples.append(s)
        if mt >= mt_end:
            break
        mt = min(mt_end, mt + max(0.25, playback_rate(keys, mt)) / 120.0)

    motion = u.SlopeSlideMotion()
    motion.set_editor_property("animation", anim)
    motion.set_editor_property("samples", samples)
    motion.set_editor_property("ground_conform_time", float(ground_conform))
    motion.set_editor_property("cancel_time", float(cancel_t))
    motion.set_editor_property("launch_time", float(launch_t))
    u.log(
        f"SLOPESLIDE_BAKE {asset_name} ({tl_name}) samples={len(samples)} "
        f"src=[{samples[0].get_editor_property('source_time'):.2f}..{samples[-1].get_editor_property('source_time'):.2f}s]"
    )
    return motion


# Exact PBZ Montage segments extracted from *_Montage.0.json + GA_SpecialMove_SlopeSlide timelines:
START_SEGS = [(0.0, 0.0, 1.6, 1.0), (1.6, 1.6, 3.6, 1.89)]
LOOP_SEGS = [(0.0, 0.0, 2.5833333, 1.0)]
END_RUN_SEGS = [(0.0, 0.0, 1.0, 2.0), (0.5, 1.0, 2.78, 1.0)]
END_JUMP_SEGS = [(0.0, 0.0, 2.0, 2.0), (1.0, 2.0, 3.35, 1.0)]
SLOPE_JUMP_SEGS = [(0.0, 1.85, 3.50, 1.0)]

motions = {
    # GroundEnter: snappy dive-to-crouch starting at montage_t=0.90s through 2.00s (BeginGroundConform at 1.335s).
    "GroundEnter": bake_montage("Hun_HuaSha_Start_ToJump", "GroundEnter", START_SEGS, 0.90, 2.00, ground_conform=1.335),
    # FallEnter: full airborne drop entry from montage_t=0.00s through 2.00s.
    "FallEnter": bake_montage("Hun_HuaSha_Start_ToJump", "FallEnter", START_SEGS, 0.00, 2.00, ground_conform=1.335),
    # SlidingLoop: continuous 30-deg sideways sand-surf crouch loop.
    "Loop": bake_montage("Hun_HuaSha_Loop", "SlidingLoop", LOOP_SEGS, 0.00, 2.5833, ground_conform=0.0),
    # GroundExiting: level-out crease -> stand-up full sprint (EndInteract at montage_t=1.091s => src=1.591s).
    "GroundExit": bake_montage("Hun_Huasha_End_ToRun", "GroundExiting", END_RUN_SEGS, 0.42, 2.05, cancel_t=1.591),
    # CliffLaunchExiting: final ramp push -> dramatic upward aerial launch flip at src=2.00s.
    "CliffExit": bake_montage("Hun_Huasha_End_ToJump", "CliffLaunchExiting", END_JUMP_SEGS, 0.88, 2.05, launch_t=2.00),
    # Jump: mid-slope jump-out (Seg 0 starts at 1.85s, Timeline len=0.80s => src=2.65s).
    "Jump": bake_montage("Hun_Unarmed_Jump_F_Start_Run_Rfoot_SlopeJump", "Jump", SLOPE_JUMP_SEGS, 0.00, 0.80),
}

# Warm desert sand & canyon sandstone materials
lib.make_directory("/Game/SlopeSlide")


def make_mat(name, color, roughness):
    path = f"/Game/SlopeSlide/{name}"
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    mat = tools.create_asset(name, "/Game/SlopeSlide", u.Material, u.MaterialFactoryNew())
    c = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant3Vector)
    c.set_editor_property("constant", u.LinearColor(*color, 1.0))
    u.MaterialEditingLibrary.connect_material_property(c, "", u.MaterialProperty.MP_BASE_COLOR)
    r = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant)
    r.set_editor_property("r", roughness)
    u.MaterialEditingLibrary.connect_material_property(r, "", u.MaterialProperty.MP_ROUGHNESS)
    u.MaterialEditingLibrary.recompile_material(mat)
    assert lib.save_loaded_asset(mat, False)
    return mat


sand_mat = make_mat("M_SlopeSlideSand", (0.64, 0.46, 0.25), 0.92)
ripple_mat = make_mat("M_SlopeSlideRipple", (0.50, 0.34, 0.17), 0.95)
canyon_mat = make_mat("M_SlopeSlideCanyon", (0.34, 0.23, 0.14), 0.90)
dust_mat = make_mat("M_SlopeSlideDust", (0.82, 0.68, 0.44), 0.98)

# Assign baked motions & dust material onto BP_PBZPlayerCharacter.
pawn = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
comp = u.get_default_object(pawn.generated_class()).get_editor_property("slope_slide")
comp.set_editor_property("motions", motions)
comp.set_editor_property("dust_material", dust_mat)
assert lib.save_loaded_asset(pawn, False)

# Build both SlopeSlide sand courses in /Game/Traversal/Maps/L_TraversalTest (preserving all existing actors!).
levels = u.get_editor_subsystem(u.LevelEditorSubsystem)
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
assert levels.load_level("/Game/Traversal/Maps/L_TraversalTest")

existing = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
ladder_bp = lib.load_asset("/Game/Ladder/BP_TrainingLadder")
wood_mat = lib.load_asset("/Game/Ladder/M_LadderWood")
deck_mat = lib.load_asset("/Game/PlumPole/Materials/M_PlumPoleOchre")
cube_mesh = lib.load_asset("/Engine/BasicShapes/Cube")

RUNG = 49.5


def spawn_box(label, folder, loc, scale, mat, rot=None, collision=True):
    if label in existing:
        return existing[label]
    a = actors.spawn_actor_from_class(u.StaticMeshActor, loc, rot or u.Rotator())
    a.set_actor_label(label)
    a.set_folder_path(folder)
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


def build_spline_chute(prefix, folder, pts, width, exit_type):
    """Build ASlopeSlideTrack + seamless tiled sand chute segments + sandstone canyon rails + wind ripples."""
    track_lbl = f"{prefix} - Track"
    if track_lbl not in existing:
        tr = actors.spawn_actor_from_class(u.SlopeSlideTrack, pts[0], u.Rotator())
        tr.set_actor_label(track_lbl)
        tr.set_folder_path(folder)
        tr.set_editor_property("exit_type", exit_type)
        tr.set_editor_property("track_width", float(width))
        tr.set_editor_property("min_slide_speed", 500.0)
        tr.set_editor_property("max_slide_speed", 1500.0)
        tr.set_editor_property("slide_acceleration", 600.0)
        tr.set_editor_property("centering_stiffness", 1.0)
        sp = tr.get_editor_property("spline")
        sp.clear_spline_points(False)
        for p in pts:
            sp.add_spline_point(p, u.SplineCoordinateSpace.WORLD, False)
        sp.update_spline()

    thick = 60.0
    half_thick = thick * 0.5
    for i in range(len(pts) - 1):
        p0, p1 = pts[i], pts[i + 1]
        d = u.Vector(p1.x - p0.x, p1.y - p0.y, p1.z - p0.z)
        seg_len = math.sqrt(d.x * d.x + d.y * d.y + d.z * d.z)
        horiz = math.sqrt(d.x * d.x + d.y * d.y)
        yaw = math.degrees(math.atan2(d.y, d.x))
        pitch = math.degrees(math.atan2(d.z, horiz))  # negative pitching downhill along local +X
        rot = u.Rotator(pitch=pitch, yaw=yaw, roll=0.0)

        # Compute exact surface normal perpendicular to downhill +X and horizontal right!
        rad_p = math.radians(pitch)
        rad_y = math.radians(yaw)
        fx, fy = math.cos(rad_y), math.sin(rad_y)
        nx = -math.sin(rad_p) * fx
        ny = -math.sin(rad_p) * fy
        nz = math.cos(rad_p)
        rx, ry = -fy, fx  # UE left-handed Up x Fwd = Right

        mid = u.Vector((p0.x + p1.x) * 0.5, (p0.y + p1.y) * 0.5, (p0.z + p1.z) * 0.5)
        slab_center = u.Vector(mid.x - nx * half_thick, mid.y - ny * half_thick, mid.z - nz * half_thick)
        spawn_box(
            f"{prefix} - Sand Seg {i:02d}",
            folder,
            slab_center,
            u.Vector((seg_len + 36.0) / 100.0, (width + 40.0) / 100.0, thick / 100.0),
            sand_mat,
            rot=rot,
            collision=True,
        )

        # Flanking low desert sandstone side curbs (52 cm tall so camera and vistas stay completely unobstructed)
        for s_idx, sign in enumerate((-1.0, 1.0)):
            lat = sign * (width * 0.5 + 32.0)
            wall_pos = u.Vector(mid.x + rx * lat + nx * 16.0, mid.y + ry * lat + ny * 16.0, mid.z + nz * 16.0)
            bank_lbl = f"{prefix} - Bank {s_idx}_{i:02d}"
            bank_scale = u.Vector((seg_len + 36.0) / 100.0, 0.55, 0.52)
            if bank_lbl in existing:
                b_act = existing[bank_lbl]
                b_act.set_actor_location_and_rotation(wall_pos, rot, False, False)
                b_act.set_actor_scale3d(bank_scale)
            else:
                spawn_box(bank_lbl, folder, wall_pos, bank_scale, canyon_mat, rot=rot, collision=True)

        # Subtle sand wind-ripple cross-band every 2nd segment (NoCollision) so 15 m/s speed reads vividly!
        if i % 2 == 1:
            rip_pos = u.Vector(mid.x + nx * 0.6, mid.y + ny * 0.6, mid.z + nz * 0.6)
            spawn_box(
                f"{prefix} - Ripple {i:02d}",
                folder,
                rip_pos,
                u.Vector(0.28, (width - 10.0) / 100.0, 0.02),
                ripple_mat,
                rot=rot,
                collision=False,
            )


# ==============================================================================
# ROUTE A: 37m Sweeping S-Curved 30-deg Desert Sand Chute -> GroundExiting Run-Out
# Placed at X=-2600, Y=[1100..5256], Z=[1851..0] (wide-open -X/+Y quadrant).
# ==============================================================================
F_A = "Traversal/SlopeSlide"
AX = -2600.0
A_STEPS = 32
A_Z = 72.0 + A_STEPS * RUNG + 195.0  # 1851.0 cm
A_RUN = A_Z / math.tan(math.radians(30.0))  # 3206.02 cm

if "SlopeSlide Ladder" not in existing:
    lad = actors.spawn_actor_from_class(ladder_bp.generated_class(), u.Vector(AX, 1100.0, 0.0), u.Rotator(yaw=90.0))
    lad.set_actor_label("SlopeSlide Ladder")
    lad.set_folder_path(F_A)
    lad.set_editor_property("steps", A_STEPS)
    lad.set_editor_property("rung_spacing", RUNG)
    for prop, mat in (("rails", wood_mat), ("rungs", wood_mat), ("deck", deck_mat)):
        if mat:
            lad.get_editor_property(prop).set_material(0, mat)

# Summit entry apron (Y=[1727..2050], Z=1851)
spawn_box("SlopeSlide - Summit Apron", F_A, u.Vector(AX, 1888.5, A_Z * 0.5), u.Vector(6.24, 3.23, A_Z / 100.0), canyon_mat)
spawn_box("SlopeSlide - Summit Top Sand", F_A, u.Vector(AX, 1888.5, A_Z + 0.5), u.Vector(6.20, 3.20, 0.02), sand_mat, collision=False)

pts_a = []
N_A = 26
for k in range(N_A + 1):
    u_t = k / float(N_A)
    y = 2050.0 + u_t * A_RUN
    z = A_Z * (1.0 - u_t)
    x = AX + 230.0 * math.sin(2.0 * math.pi * u_t)
    pts_a.append(u.Vector(x, y, z))

build_spline_chute("SlopeSlide", F_A, pts_a, width=540.0, exit_type=u.SlopeSlideExitType.RUN_OUT)

# ==============================================================================
# ROUTE B: 23m 30-deg Cliff-Launch Sand Ramp -> CliffLaunchExiting Aerial Flip
# Placed at X=-4200, Y=[1100..4047], Z=[1653..500] launching off a 5m sandstone lip!
# ==============================================================================
F_B = "Traversal/SlopeSlideCliff"
BX = -4200.0
B_STEPS = 28
B_TOP_Z = 72.0 + B_STEPS * RUNG + 195.0  # 1653.0 cm
B_LIP_Z = 500.0
B_RUN = (B_TOP_Z - B_LIP_Z) / math.tan(math.radians(30.0))  # 1997.05 cm

if "SlopeSlide Cliff Ladder" not in existing:
    lad_b = actors.spawn_actor_from_class(ladder_bp.generated_class(), u.Vector(BX, 1100.0, 0.0), u.Rotator(yaw=90.0))
    lad_b.set_actor_label("SlopeSlide Cliff Ladder")
    lad_b.set_folder_path(F_B)
    lad_b.set_editor_property("steps", B_STEPS)
    lad_b.set_editor_property("rung_spacing", RUNG)
    for prop, mat in (("rails", wood_mat), ("rungs", wood_mat), ("deck", deck_mat)):
        if mat:
            lad_b.get_editor_property(prop).set_material(0, mat)

spawn_box("SlopeSlide Cliff - Summit Apron", F_B, u.Vector(BX, 1888.5, B_TOP_Z * 0.5), u.Vector(6.24, 3.23, B_TOP_Z / 100.0), canyon_mat)
spawn_box("SlopeSlide Cliff - Lip Plinth", F_B, u.Vector(BX, 2050.0 + B_RUN - 95.0, (B_LIP_Z - 35.0) * 0.5), u.Vector(6.24, 1.90, (B_LIP_Z - 35.0) / 100.0), canyon_mat)

pts_b = []
N_B = 16
for k in range(N_B + 1):
    u_t = k / float(N_B)
    y = 2050.0 + u_t * B_RUN
    z = B_TOP_Z - (B_TOP_Z - B_LIP_Z) * u_t
    pts_b.append(u.Vector(BX, y, z))

build_spline_chute("SlopeSlide Cliff", F_B, pts_b, width=540.0, exit_type=u.SlopeSlideExitType.CLIFF_LAUNCH)

assert levels.save_current_level()

u.log("SLOPESLIDE_COURSE_READY")
