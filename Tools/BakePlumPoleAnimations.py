import math
import unreal as u

ROOT = "/Game/PlumPole"
ANIM = ROOT + "/Animations"


assets = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
assets.make_directory(ANIM)
mesh = u.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")
skeleton = mesh.skeleton
idle = u.load_asset("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle")
idle_pose = idle.get_anim_pose_at_time(0, u.AnimPoseEvaluationOptions())
W = u.AnimPoseSpaces.WORLD
L = u.AnimPoseSpaces.LOCAL


def unit(v):
    return v / max(v.length(), 0.000001)


def mul(a, b):
    return u.Quat(
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    )


def between(a, b):
    a, b = unit(a), unit(b)
    cross = a.cross(b)
    w = 1.0 + a.dot(b)
    size = math.sqrt(cross.dot(cross) + w * w)
    if size < 0.000001:
        axis = unit(a.cross(u.Vector(0, 0, 1)))
        return u.Quat(axis.x, axis.y, axis.z, 0)
    return u.Quat(cross.x / size, cross.y / size, cross.z / size, w / size)


def aim(pose, bone, child, target):
    t = pose.get_bone_pose(bone, W)
    direction = pose.get_bone_pose(child, W).translation - t.translation
    t.rotation = mul(between(direction, target - t.translation), t.rotation)
    pose.set_bone_pose(t, bone, W)


def leg_ik(pose, side, ankle):
    thigh, calf, foot = [name + side for name in ("thigh_", "calf_", "foot_")]
    origin = pose.get_bone_pose(thigh, W).translation
    knee = pose.get_bone_pose(calf, W).translation
    current = pose.get_bone_pose(foot, W).translation
    upper, lower = (knee - origin).length(), (current - knee).length()
    axis = unit(ankle - origin)
    distance = max(
        abs(upper - lower) + 0.01, min((ankle - origin).length(), upper + lower - 0.01)
    )
    along = (upper * upper - lower * lower + distance * distance) / (2 * distance)
    forward = u.Vector(0, 1, 0)
    bend = unit(forward - axis * forward.dot(axis))
    aim(
        pose,
        thigh,
        calf,
        origin + axis * along + bend * math.sqrt(max(0, upper * upper - along * along)),
    )
    aim(pose, calf, foot, ankle)
    sole = pose.get_bone_pose(foot, W)
    sole.rotation = idle_pose.get_bone_pose(foot, W).rotation
    pose.set_bone_pose(sole, foot, W)


def ease(t):
    t = max(0, min(1, t))
    return t * t * (3 - 2 * t)


def make_clip(name, kind, left):
    existing = (
        assets.load_asset(ANIM + "/" + name)
        if assets.does_asset_exist(ANIM + "/" + name)
        else None
    )
    factory = u.AnimSequenceFactory()
    factory.target_skeleton, factory.preview_skeletal_mesh = skeleton, mesh
    seq = existing or tools.create_asset(name, ANIM, u.AnimSequence, factory)
    controller = seq.controller
    frames = 24
    keys = {}
    for i in range(frames + 1):
        t = i / frames
        air = math.sin(math.pi * t) ** 2 if kind != "balance" else 0
        sway = math.sin(2 * math.pi * t) if kind == "balance" else 0
        end = 1 if kind == "balance" else ease((t - 0.55) / 0.45)
        start = (1 - ease(t / 0.38)) if kind in ("near", "far") else 0
        pose = idle.get_anim_pose_at_time(0, u.AnimPoseEvaluationOptions())
        pelvis = pose.get_bone_pose("pelvis", W)
        side_sign = 1 if left else -1
        pelvis.translation += u.Vector(
            side_sign * 7 * (end - start), 0, -4 * (start + end) - 14 * air
        )
        pose.set_bone_pose(pelvis, "pelvis", W)
        for side, sign in (("l", 1), ("r", -1)):
            support = (side == "l") == left
            lift = start if support else end
            ankle = idle_pose.get_bone_pose("foot_" + side, W).translation
            ankle.x *= 1 - 0.74 * (start + end)
            ankle.y += 16 * lift + 8 * air
            ankle.z += 38 * lift + (25 if support else 40) * air
            leg_ik(pose, side, ankle)
            shoulder = pose.get_bone_pose("upperarm_" + side, W).translation
            arm = min(1, end + start + air)
            aim(
                pose,
                "upperarm_" + side,
                "lowerarm_" + side,
                shoulder
                + u.Vector(
                    sign * (10 + 45 * arm), 3 + 6 * air, -43 + 42 * arm + sign * sway
                ),
            )
            elbow = pose.get_bone_pose("lowerarm_" + side, W).translation
            aim(
                pose,
                "lowerarm_" + side,
                "hand_" + side,
                elbow + u.Vector(sign * (12 + 39 * arm), 14 + 7 * air, -36 + 36 * arm),
            )
        if kind in ("far", "entry"):
            pelvis = pose.get_bone_pose("pelvis", W)
            angle = -math.pi * ease(
                (t - (0.18 if kind == "entry" else 0.08))
                / (0.72 if kind == "entry" else 0.84)
            )
            pelvis.rotation = mul(
                u.Quat(math.sin(angle), 0, 0, math.cos(angle)), pelvis.rotation
            )
            pose.set_bone_pose(pelvis, "pelvis", W)
        for bone in pose.get_bone_names():
            if str(bone).startswith("VB "):
                continue
            transform = pose.get_bone_pose(bone, L)
            positions, rotations, scales = keys.setdefault(str(bone), ([], [], []))
            positions.append(transform.translation)
            rotations.append(transform.rotation)
            scales.append(transform.scale3d)
    controller.open_bracket("Bake Manny pole poses", False)
    if existing:
        controller.remove_all_bone_tracks(False)
    controller.set_frame_rate(u.FrameRate(30, 1), False)
    controller.set_number_of_frames(u.FrameNumber(frames), False)
    for bone, (positions, rotations, scales) in keys.items():
        controller.add_bone_curve(bone, False)
        if not controller.set_bone_track_keys(
            bone, positions, rotations, scales, False
        ):
            raise RuntimeError("Pose bake failed for " + bone)
    controller.close_bracket(False)
    assets.save_loaded_asset(seq)
    return seq


for kind, sides in [("balance", "LR"), ("entry", "L"), ("near", "LR"), ("far", "LR")]:
    for side in sides:
        make_clip("A_PlumPole" + kind.title() + "_" + side, kind, side == "L")
