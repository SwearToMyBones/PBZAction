"""Bake the extracted GA clock and root tracks for deterministic runtime sampling."""

import bisect
import json
import math
import struct
from pathlib import Path
import unreal as u

root = (
    Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
    / "Reference/PBZ_Pole"
)
objects = {
    int(p.name.split(".")[1]): json.loads(p.read_text(encoding="utf-8-sig"))
    for p in (root / "Logic").glob("*.json")
}
montages = {
    d["Name"]: d["Properties"]
    for f in (root / "Json").glob("*.json")
    if (d := json.loads(f.read_text(encoding="utf-8-sig")))["Type"] == "AnimMontage"
}


def referenced(ref):
    return objects[int(ref["ObjectPath"].rsplit(".", 1)[1])]


def rate(keys, t):
    if not keys:
        return 1.0
    if t <= keys[0]["Time"]:
        return keys[0]["Value"]
    for a, b in zip(keys, keys[1:]):
        if t > b["Time"]:
            continue
        dt = b["Time"] - a["Time"]
        s = (t - a["Time"]) / dt
        if a["InterpMode"] == "RCIM_Linear":
            return a["Value"] + (b["Value"] - a["Value"]) * s
        return (
            (1 + 2 * s) * (1 - s) ** 2 * a["Value"]
            + s * (1 - s) ** 2 * dt * a["LeaveTangent"]
            + s * s * (3 - 2 * s) * b["Value"]
            + s * s * (s - 1) * dt * b["ArriveTangent"]
        )
    return keys[-1]["Value"]


def original_tracks(name):
    data = (root / "Anim" / (name + ".psa")).read_bytes()
    off = 0
    while off < len(data):
        tag, _, size, num = struct.unpack_from("<20siii", data, off)
        off += 32
        if tag.startswith(b"BONENAMES"):
            bones = num
            hand_index = next(
                i
                for i in range(num)
                if data[off + i * size : off + i * size + 64].split(b"\0")[0].lower()
                == b"weapon_r"
            )
            qx, qy, qz, qw, x, y, z = struct.unpack_from(
                "<7f", data, off + hand_index * size + 76
            )
            bind = u.Transform(
                location=u.Vector(x, -y, z), rotation=u.Quat(qx, -qy, qz, qw).rotator()
            )
        if tag.startswith(b"ANIMKEYS"):
            roots, grips = [], []
            for i in range(num // bones):
                pos = off + i * bones * size
                roots.append(struct.unpack_from("<3f", data, pos))
                x, y, z, qx, qy, qz, qw = struct.unpack_from(
                    "<7f", data, pos + hand_index * size
                )
                grips.append((u.Vector(x, -y, z), u.Quat(qx, -qy, qz, qw)))
            return roots, grips, bind
        off += size * num
    raise ValueError(name)


def retarget_grip_keys(clip, target, keys, fps):
    source = u.load_asset("/Game/PlumPole/Retarget/Hun/A_" + clip)
    opts = u.AnimPoseEvaluationOptions()
    result = []
    for i, (pos, rot) in enumerate(keys):
        t = min(i / fps, target.get_play_length(), source.get_play_length())
        sh = source.get_anim_pose_at_time(t, opts).get_bone_pose(
            "hand_r", u.AnimPoseSpaces.WORLD
        )
        th = target.get_anim_pose_at_time(t, opts).get_bone_pose(
            "hand_r", u.AnimPoseSpaces.WORLD
        )
        basis = th.rotation.inversed() * sh.rotation
        result.append((basis.rotate_vector(pos), basis * rot))
    return result


def build(timeline, lion_head=False):
    name = timeline["Name"]
    p = timeline["Properties"]
    start = p.get("StartTimeSeconds", 0.0)
    stop = p["SequenceLength"]
    track = u.PlumPoleMotionTrack()
    keys = next(
        (
            c["FloatCurve"]["Keys"]
            for c in p.get("FloatCurves", [])
            if c["CurveName"] == "Rate"
        ),
        [],
    )
    land_start, land_end = start, stop
    scale_windows = []
    montage = None
    for action in p["Actions"]:
        obj = referenced(action["Action"])
        props = obj.get("Properties", {})
        when = action["StartTime"]
        until = when + action["duration"]
        if obj["Type"] == "LGAAction_PlayMontage":
            rules = props.get("ActivationRequirements", {})
            tag = "CharacterState.HasTempWeapon.HouHouHouHead"
            requires_head = tag in rules.get("RequireTags", [])
            excludes_head = tag in rules.get("IgnoreTags", [])
            if (lion_head or not requires_head) and (
                not lion_head or not excludes_head
            ):
                montage = props["MontageToPlay"]["ObjectName"].split("'")[1]
        if props.get("Action Phase", {}).get("TagName", "").endswith(".Combo"):
            track.set_editor_property("combo_time", when)
        if props.get("Action Phase", {}).get("TagName", "").endswith(".Act"):
            track.set_editor_property("act_time", when)
        if props.get("Action Phase", {}).get("TagName", "").endswith(".Cancel"):
            track.set_editor_property("cancel_time", when)
        if "CharacterState.LionDancing.PreJump" in props.get("DurationTags", []):
            track.set_editor_property("dash_interrupt_window", u.Vector2D(when, until))
        if obj["Type"] == "GAAction_JumpTimeline_C":
            stop = min(stop, when)
            track.set_editor_property("next_timeline", props["Timeline"])
        if obj["Type"] == "LGAAction_MotionWarping":
            mod = referenced(props["RootMotionModifier"]).get("Properties", {})
            if "Scale" in mod:
                scale_windows.append((when, until, mod["Scale"]["Y"]))
            if mod.get("WarpTargetName") != "Land":
                continue
            if mod.get("bWarpTranslation", True):
                track.set_editor_property("warp_to_land", True)
                land_start, land_end = when, until
                if name == "Dash":
                    track.set_editor_property(
                        "turn_end_time",
                        when
                        + (until - when) * mod.get("WarpRotationTimeMultiplier", 1.0),
                    )
            elif not mod.get("bWarpTranslation", True):
                track.set_editor_property("turn_end_time", until)
    if not montage:
        raise ValueError(name)
    m = montages[montage]
    segments = m["SlotAnimTracks"][0]["AnimTrack"]["AnimSegments"]
    seg = segments[0]
    clip = seg["AnimReference"]["ObjectName"].split("'")[1]
    track.set_editor_property(
        "animation", u.load_asset("/Game/PlumPole/Animations/PBZ/Manny_A_" + clip)
    )
    assert track.get_editor_property("animation")
    track.set_editor_property("blend_in", m.get("BlendIn", {}).get("BlendTime", 0.25))
    track.set_editor_property("blend_out", m.get("BlendOut", {}).get("BlendTime", 0.25))
    track.set_editor_property(
        "circular_blend",
        m.get("BlendIn", {}).get("BlendOption", "").endswith("CircularIn"),
    )
    roots, grips, _ = original_tracks(clip)
    fps = (len(roots) - 1) / track.get_editor_property("animation").get_play_length()

    def sequence_time(t):
        segment = next(s for s in reversed(segments) if t >= s.get("StartPos", 0))
        assert segment["AnimReference"] == seg["AnimReference"]
        return min(
            segment["AnimEndTime"],
            segment.get("AnimStartTime", 0)
            + (t - segment.get("StartPos", 0)) * segment.get("AnimPlayRate", 1),
        )

    def position(t):
        key = min(sequence_time(t) * fps, len(roots) - 1)
        j = min(int(key), len(roots) - 2)
        return tuple(a + (b - a) * (key - j) for a, b in zip(roots[j], roots[j + 1]))

    def scaled_position(t):
        x, y, z = position(t)
        for begin, end, scale in scale_windows:
            if t > begin:
                y += (scale - 1) * (position(min(t, end))[1] - position(begin)[1])
        return x, y, z

    first, last = scaled_position(start), scaled_position(stop)
    track.set_editor_property("forward_distance", first[1] - last[1])
    # Integrate dt/d(source time) first; invert the table to sample by game time.
    count = max(1, math.ceil((stop - start) * 480))
    step = (stop - start) / count
    clock = [0.0]
    for i in range(count):
        clock.append(clock[-1] + step / rate(keys, start + (i + 0.5) * step))
    samples = []
    clip_times = []
    grip_samples = []
    grip_keys = retarget_grip_keys(
        clip, track.get_editor_property("animation"), grips, fps
    )
    n = max(1, math.ceil(clock[-1] * 120))
    for i in range(n + 1):
        game = clock[-1] * i / n
        j = max(0, min(count - 1, bisect.bisect_right(clock, game) - 1))
        t = start + step * (j + (game - clock[j]) / (clock[j + 1] - clock[j]))
        x, y, z = scaled_position(t)
        clip_times.append(sequence_time(t))
        frame = min(clip_times[-1] * fps, len(grip_keys) - 1)
        k = min(int(frame), len(grip_keys) - 2)
        weight = frame - k
        p0, q0 = grip_keys[k]
        p1, q1 = grip_keys[k + 1]
        grip_samples.append(
            u.Transform(
                location=p0 + (p1 - p0) * weight,
                rotation=q0.slerp_quat(q1, weight).rotator(),
            )
        )
        forward = (
            (y - first[1]) / (last[1] - first[1])
            if abs(last[1] - first[1]) > 0.1
            else 0.0
        )
        if abs(last[2] - first[2]) > 0.1:
            height = (z - first[2]) / (last[2] - first[2])
        else:
            # Vertical jumps with stationary root Z carry their airborne arc in the pelvis.
            a, b = position(land_start)[1], position(min(stop, land_end))[1]
            height = max(0, min(1, (y - a) / (b - a))) if abs(b - a) > 0.1 else forward
        samples.append(u.Vector4(forward, x - first[0], height, t))
    track.set_editor_property("samples", samples)
    track.set_editor_property("lion_head_grip", grip_samples)
    if len(segments) > 1:
        track.set_editor_property("clip_times", clip_times)
    track.set_editor_property("seconds", clock[-1])
    u.log(f"POLE_CLOCK {name} {clip} start={start} stop={stop} seconds={clock[-1]:.5f}")
    return track


supported = {
    "Break",
    "JumpOutAttack",
    "Attack_L",
    "Attack_R",
    "Hit_L",
    "Hit_R",
    "Idle_L",
    "Idle_R",
    "Jump_L",
    "Jump_R",
    "Dash",
    "JumpOff",
    "JumpToPlatform_L",
    "JumpToPlatform_R",
}
tracks = {
    d["Name"]: build(d)
    for d in objects.values()
    if d["Type"] == "LGATimeline" and d["Name"] in supported
}
assert set(tracks) == supported
variants = {}
for timeline in objects.values():
    if timeline["Type"] != "LGATimeline" or timeline["Name"] not in supported:
        continue
    if any(
        "CharacterState.HasTempWeapon.HouHouHouHead"
        in referenced(a["Action"])
        .get("Properties", {})
        .get("ActivationRequirements", {})
        .get("RequireTags", [])
        and referenced(a["Action"])["Type"] == "LGAAction_PlayMontage"
        for a in timeline["Properties"]["Actions"]
    ):
        variants[timeline["Name"]] = build(timeline, True)
lib = u.EditorAssetLibrary
folder = "/Game/PlumPole/Retarget"
name = "DA_PlumPoleMotion"
path = folder + "/" + name
if lib.does_asset_exist(path):
    profile = lib.load_asset(path)
else:
    factory = u.DataAssetFactory()
    factory.set_editor_property("data_asset_class", u.PlumPoleMotionProfile)
    profile = u.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, u.PlumPoleMotionProfile, factory
    )
head = lib.load_asset(
    "/Game/PlumPole/LionHead/SK_PBZLionHead/SkeletalMeshes/SK_PBZLionHead"
)
assert head
profile.set_editor_property("lion_head_mesh", head)
profile.set_editor_property(
    "ground_grip", original_tracks("Hun_LionHead_B_Battle_Idle_L")[2]
)
profile.set_editor_property("tracks", tracks)
profile.set_editor_property("lion_head_tracks", variants)
lib.save_loaded_asset(profile, False)
character = lib.load_asset("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter")
u.get_default_object(character.generated_class()).get_editor_property(
    "plum_pole_traversal"
).set_editor_property("motion_profile", profile)
lib.save_loaded_asset(character, False)

animation_bp = lib.load_asset("/Game/PlumPole/Animations/ABP_PlumPoleManny")
assert u.PlumPoleMotionProfile.configure_traversal_slot(animation_bp)
u.BlueprintEditorLibrary.compile_blueprint(animation_bp)
assert lib.save_loaded_asset(animation_bp, False)

