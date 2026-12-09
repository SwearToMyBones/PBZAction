"""UE 5.8 editor commandlet. Run PrepareHunRig.py first."""

import os
import json
import struct
from pathlib import Path
import unreal as u

project = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
group = os.environ.get("PBZ_IMPORT_SET")
traversal = group in ("Ladder", "Vault", "SideRun", "Gap", "DownSlide", "SlopeSlide", "RopeSwing")
inputs = project / ("Reference/PBZ_Traversal" if traversal else "Reference/PBZ_Pole")
animation_directory = inputs / (group if traversal else "Anim")
if group == "Gap":
    inputs = project / "Reference/PBZ_Hook"
    animation_directory = inputs / "Anim"
stage = project / "Saved/HunImport"
rig_folder = "/Game/PlumPole/Retarget/Hun"
src = f"/Game/{group}/Source" if traversal else rig_folder
dst = f"/Game/{group}/Animations" if traversal else "/Game/PlumPole/Animations/PBZ"
lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
for directory in [src, dst]:
    lib.make_directory(directory)


def assets_of(folder, cls):
    return [
        a for p in lib.list_assets(folder) if isinstance(a := lib.load_asset(p), cls)
    ]


meshes = assets_of(rig_folder, u.SkeletalMesh)
if not meshes:
    task = u.AssetImportTask()
    task.filename = str(stage / "SK_HunPole.glb")
    task.destination_path = rig_folder
    task.automated = True
    task.save = True
    tools.import_asset_tasks([task])
    meshes = assets_of(rig_folder, u.SkeletalMesh)
assert len(meshes) == 1, meshes
source = meshes[0]
target = lib.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")
target_rig = lib.load_asset("/Game/PlumPole/Retarget/IKR_PlumPoleManny")


def make(name, cls, factory):
    path = "/Game/PlumPole/Retarget/" + name
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    return tools.create_asset(name, "/Game/PlumPole/Retarget", cls, factory())


rig = make("IKR_HunPole", u.IKRigDefinition, u.IKRigDefinitionFactory)
rc = u.IKRigController.get_controller(rig)
assert rc.set_skeletal_mesh(source)
if not rc.get_retarget_chains():
    if not rc.apply_auto_generated_retarget_definition():
        assert rc.set_retarget_root("pelvis")
        for chain in u.IKRigController.get_controller(target_rig).get_retarget_chains():
            rc.add_retarget_chain(
                chain.chain_name,
                chain.start_bone.bone_name,
                chain.end_bone.bone_name,
                "None",
            )
    rc.set_root_motion_bone("root")
if not traversal:
    lib.save_loaded_asset(rig, False)
rt = make("RTG_HunToManny", u.IKRetargeter, u.IKRetargetFactory)
ctrl = u.IKRetargeterController.get_controller(rt)
if not traversal:
    ctrl.set_ik_rig(u.RetargetSourceOrTarget.SOURCE, rig)
    ctrl.set_ik_rig(u.RetargetSourceOrTarget.TARGET, target_rig)
if not ctrl.get_num_retarget_ops():
    ctrl.add_default_ops()
if not traversal:
    ctrl.auto_map_chains(u.AutoMapChainType.EXACT, True)
    lib.save_loaded_asset(rt, False)


def read_animation(path):
    raw = path.read_bytes()
    chunks = {}
    offset = 0
    while offset < len(raw):
        name, _, size, count = struct.unpack_from("<20siii", raw, offset)
        offset += 32
        chunks[name.rstrip(b"\0")] = (offset, size, count)
        offset += size * count
    sel = json.loads((stage / "bones.json").read_text())
    begin, size, count = chunks[b"BONENAMES"]
    indices = {}
    for j in range(count):
        name = (
            raw[begin + j * size : begin + j * size + 64]
            .split(b"\0")[0]
            .decode()
            .lower()
        )
        if name in sel:
            indices[name] = j
    assert len(indices) == len(sel)
    base, stride, total = chunks[b"ANIMKEYS"]
    frames = total // count
    scale_base, scale_size, scale_count = chunks[b"SCALEKEYS"]
    assert scale_count == total
    props = next(
        (
            o["Properties"]
            for f in (inputs / "Json").glob(path.stem + ".*.json")
            if (o := json.loads(f.read_text(encoding="utf-8-sig")))["Type"]
            == "AnimSequence"
        ),
        {},
    )
    export_rate = struct.unpack_from("<f", raw, chunks[b"ANIMINFO"][0] + 152)[0]
    length = props.get("SequenceLength", frames / export_rate)
    fps = round((frames - 1) / length)
    assert abs((frames - 1) / fps - length) < 0.001
    asset_path = src + "/A_" + path.stem
    if lib.does_asset_exist(asset_path):
        return lib.load_asset(asset_path)
    factory = u.AnimSequenceFactory()
    factory.target_skeleton = source.skeleton
    factory.preview_skeletal_mesh = source
    clip = tools.create_asset("A_" + path.stem, src, u.AnimSequence, factory)
    c = clip.controller
    c.open_bracket("Import extracted bone tracks", False)
    c.set_frame_rate(u.FrameRate(fps, 1), False)
    c.set_number_of_frames(u.FrameNumber(frames - 1), False)
    for name, j in indices.items():
        pos, rot, scale = [], [], []
        for frame in range(frames):
            k = frame * count + j
            x, y, z, qx, qy, qz, qw, _ = struct.unpack_from(
                "<8f", raw, base + k * stride
            )
            sx, sy, sz, _ = struct.unpack_from("<4f", raw, scale_base + k * scale_size)
            pos.append(u.Vector(x, -y, z))
            rot.append(u.Quat(qx, -qy, qz, -qw if j == 0 else qw))
            scale.append(u.Vector(sx, sy, sz))
        assert c.add_bone_curve(name, False)
        assert c.set_bone_track_keys(name, pos, rot, scale, False)
    u.PlumPoleMotionProfile.finalize_imported_tracks(clip)
    c.close_bracket(False)
    lib.save_loaded_asset(clip, False)
    return clip


paths = sorted(animation_directory.glob("*.psa"))
if group == "Gap":
    paths = [p for p in paths if p.stem.startswith("Hun_ShaChi_Hook_Flying_")]
    assert len(paths) == 5, paths
if group == "Vault":
    paths = [p for p in paths if p.stem.startswith(("M_Neutral_", "Hun_Wall_Run_", "Hun_Traversal_Hurdle_Stand_", "Hun_GASP_Run_Stop_F_Rfoot"))]
clips = [read_animation(p) for p in paths]
args = u.IKRetargetBatchOperationInputs()
args.assets_to_retarget = [lib.find_asset_data(a.get_path_name()) for a in clips]
args.source_mesh = source
args.target_mesh = target
args.ik_retarget_asset = rt
args.target_path = dst
args.prefix = "Manny_"
args.overwrite_existing_files = True
args.include_referenced_assets = False
results = u.IKRetargetBatchOperation.run_batch_retarget(args)
assert len(results) == len(clips), len(results)
for result in results:
    asset = result.get_asset()
    assert asset.get_editor_property("skeleton") == target.skeleton
    asset.set_editor_property("force_root_lock", True)
    lib.save_loaded_asset(asset, False)
u.log("POLE_RETARGETED " + str(len(results)))


