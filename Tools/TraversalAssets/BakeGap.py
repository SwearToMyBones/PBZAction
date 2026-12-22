"""Bake Gap motion data to the review folder only."""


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


shot = segments("Flying_Shot")

start, pos, _ = bake(segments("Start"), u.Vector(0, 0, 0))

flight, pos, _ = bake(shot[:-1], pos)

landing, _, offset = bake(shot[-1:], pos)

# End_01 reaches the deck at about source frame 18 (60 Hz) on Manny.

contact = root(landing.get_editor_property("animation"), 0.30) + offset


assert 1100 < contact.x < 1300 and abs(contact.z) < 4, contact
import sys
sys.path.insert(0, str(project / "Tools"))
from TraversalAssets.Staging import stage
stage("Gap", "/Game/Gap/DA_GapCrossing", start=start, flight=flight, landing=landing, contact_root=contact)
