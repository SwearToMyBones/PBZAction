"""Bake a two-bone arm correction into copies of Manny's traversal clips."""

import math
import unreal as u


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def mul(a, k):
    return tuple(x * k for x in a)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def length(a):
    return math.sqrt(dot(a, a))


def unit(a):
    return mul(a, 1 / max(length(a), 1e-9))


def cross(a, b):
    x, y, z = a
    i, j, k = b
    return y * k - z * j, z * i - x * k, x * j - y * i


def inv(q):
    return (-q[0], -q[1], -q[2], q[3])


def product(a, b):
    return add(add(mul(a[:3], b[3]), mul(b[:3], a[3])), cross(a[:3], b[:3])) + (
        a[3] * b[3] - dot(a[:3], b[:3]),
    )


def between(a, b):
    return unit(cross(a, b) + (length(a) * length(b) + dot(a, b),))


def xyz(v):
    return (v.x, v.y, v.z)


def quat(q):
    return xyz(q) + (q.w,)


def smooth(x):
    t = max(0, min(1, x))
    return t * t * (3 - 2 * t)


def correct(name, side, begin, end, high=False):
    lib = u.EditorAssetLibrary
    path = "/Game/Vault/Animations/Manny_A_" + name
    source = lib.load_asset(path)
    dest = path + "_Contact"
    clip = (
        lib.load_asset(dest)
        if lib.does_asset_exist(dest)
        else lib.duplicate_asset(path, dest)
    )
    bones = [n + "_" + side for n in ("upperarm", "lowerarm", "hand")]
    keys = [([], [], []) for bone in bones]
    options = u.AnimPoseEvaluationOptions()
    frames = u.AnimationLibrary.get_num_frames(source)
    for frame in range(frames + 1):
        time = source.get_play_length() * frame / frames
        pose = source.get_anim_pose_at_time(time, options)

        def world(n):
            return pose.get_bone_pose(n, u.AnimPoseSpaces.WORLD)

        shoulder, elbow, wrist = [xyz(world(n).translation) for n in bones]
        finger = world("middle_01_" + side).translation
        root = world("root").translation
        weight = smooth((time - begin + 0.15) / 0.15) * smooth(
            (end + 0.14 - time) / 0.14
        )
        # The capsule follows the scaled root while the mesh retains its root-relative pose.
        gap = finger.z - root.z + root.z * 100 / 103 + 2 - 103
        correction = (0, 0, -gap * weight)
        if high:
            # Approach outside the lip, then plant on the deck before pushing away.
            rise = smooth((time - 0.57) / 0.095)
            depth = -15 + 27 * smooth((time - 0.635) / 0.055)
            gap = finger.z + root.z * (200 / 176 - 1) + 2 - 203
            fade = smooth((0.81 - time) / 0.08)
            correction = (
                0,
                (depth - (finger.y - 43)) * weight,
                -max(-48, min(38, gap)) * rise * fade,
            )
        goal = add(wrist, correction)
        axis = unit(sub(goal, shoulder))
        upper = sub(elbow, shoulder)
        lower = sub(wrist, elbow)
        reach = min(length(sub(goal, shoulder)), length(upper) + length(lower) - 0.01)
        along = (dot(upper, upper) - dot(lower, lower) + reach * reach) / (2 * reach)
        bend = unit(sub(upper, mul(axis, dot(upper, axis))))
        elbow_target = add(
            mul(axis, along),
            mul(bend, math.sqrt(max(0, dot(upper, upper) - along * along))),
        )
        changes = [
            between(upper, elbow_target),
            between(lower, sub(mul(axis, reach), elbow_target)),
            (0, 0, 0, 1),
        ]
        parent_change = (0, 0, 0, 1)
        for bone, tracks, change in zip(bones, keys, changes):
            local = pose.get_bone_pose(bone, u.AnimPoseSpaces.LOCAL)
            rotation = quat(local.rotation)
            if weight > 0:
                absolute = quat(world(bone).rotation)
                delta = product(inv(parent_change), change)
                rotation = product(
                    rotation, product(inv(absolute), product(delta, absolute))
                )
            tracks[0].append(local.translation)
            tracks[1].append(u.Quat(*unit(rotation)))
            tracks[2].append(local.scale3d)
            parent_change = change
    controller = clip.controller
    controller.open_bracket("Fit support hand to ledge", False)
    try:
        for bone, tracks in zip(bones, keys):
            assert controller.set_bone_track_keys(bone, *tracks, False)
    finally:
        controller.close_bracket(False)
    assert lib.save_loaded_asset(clip, False)


correct("Hun_Traversal_Hurdle_Stand_V2_Rfoot", "r", 0.38, 0.57)
correct("M_Neutral_Traversal_Hurdle_1_0_run_F_V2_Rfoot_Hun", "r", 0.91, 1.04)
correct("M_Neutral_Traversal_Mantle_1_0_stand_F_Lfoot_Hun", "l", 0.39, 0.62)
correct("M_Neutral_Traversal_Mantle_1_0_run_F_Lfoot_Hun", "r", 0.54, 0.62)

correct("Hun_Wall_Run_Up_Low_RunStart", "r", 0.62, 0.73, high=True)

