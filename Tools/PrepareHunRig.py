"""Build a glTF skin for UE's IK editor from the extracted ActorX mesh and bind pose.
Run with Python, numpy and scipy from the project root. Geometry is for pose preview.
"""

import json
import re
import struct
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

BASE = Path("Reference/PBZ_Pole")
OUT = Path("Saved/HunImport")
OUT.mkdir(parents=True, exist_ok=True)


def chunks(path):
    data = path.read_bytes()
    result = {}
    pos = 0
    while pos < len(data):
        name, _, size, count = struct.unpack_from("<20siii", data, pos)
        start = pos + 32
        pos = start + size * count
        result[name.rstrip(b"\0").decode()] = memoryview(data)[start:pos]
    return result


bone_format = struct.Struct("<64siii4f3f4f")


def bones(block):
    return [
        (r[0].split(b"\0")[0].decode().lower(), r[3], r[4:8], r[8:11])
        for r in bone_format.iter_unpack(block)
    ]


mesh = chunks(BASE / "Mesh/Hun_Skin.pskx")
reference = bones(chunks(next((BASE / "Anim").glob("*.psa")))["BONENAMES"])
mesh_bones = bones(mesh["REFSKELT"])
# Retain the deform chains Manny can express and their actual parents.
keep = set()
for i, (name, parent, *_) in enumerate(reference):
    if re.fullmatch(
        r"root|pelvis|spine_\d+|neck_\d+|head|(clavicle|upperarm|lowerarm|hand|thigh|calf|foot|ball|(?:thumb|index|middle|ring|pinky)_(?:0[1-3]|metacarpal))_[lr]",
        name,
    ):
        while i >= 0 and i not in keep:
            keep.add(i)
            i = reference[i][1]
selected = sorted(keep)
names = [reference[i][0] for i in selected]
nodes, worlds = [], []
for index in selected:
    name, parent, q, p = reference[index]
    x, y, z, w = q
    rotation = [-x, -z, -y, w]
    translation = (np.array(p)[[0, 2, 1]] / 100).tolist()
    node = dict(name=name, rotation=rotation, translation=translation)
    transform = np.eye(4)
    transform[:3, :3] = Rotation.from_quat(rotation).as_matrix()
    transform[:3, 3] = translation
    if parent >= 0:
        j = selected.index(parent)
        nodes[j].setdefault("children", []).append(len(nodes))
        transform = worlds[j] @ transform
    worlds.append(transform)
    nodes.append(node)

raw = bytearray()
views, accessors = [], []


def accessor(array, dtype, ctype, kind):
    a = np.ascontiguousarray(array, dtype=dtype)
    raw.extend(bytes((-len(raw)) % 4))
    views.append(dict(buffer=0, byteOffset=len(raw), byteLength=a.nbytes))
    raw.extend(a.tobytes())
    entry = dict(
        bufferView=len(views) - 1, componentType=ctype, count=len(a), type=kind
    )
    if kind == "VEC3":
        entry.update(min=a.min(axis=0).tolist(), max=a.max(axis=0).tolist())
    accessors.append(entry)
    return len(accessors) - 1


pts = np.frombuffer(mesh["PNTS0000"], "<f4").reshape(-1, 3)[:, [0, 2, 1]].copy() / 100
pts[:, 2] *= -1
wedges = np.ndarray(
    (len(mesh["VTXW0000"]) // 16,), "<u4", buffer=mesh["VTXW0000"], strides=(16,)
)
faces = np.ndarray(
    (len(mesh["FACE3200"]) // 18, 3), "<u4", buffer=mesh["FACE3200"], strides=(18, 4)
)
weights = np.frombuffer(
    mesh["RAWWEIGHTS"], dtype=[("w", "<f4"), ("v", "<i4"), ("b", "<i4")]
)
remap = []
for name, parent, *_ in mesh_bones:
    remap.append(
        names.index(name) if name in names else (remap[parent] if parent >= 0 else 0)
    )
influences = [{} for _ in pts]
for w, v, b in weights:
    joint = remap[b]
    influences[v][joint] = influences[v].get(joint, 0) + float(w)
joints = np.zeros((len(pts), 4), np.uint16)
values = np.zeros((len(pts), 4), np.float32)
for i, inf in enumerate(influences):
    pairs = sorted(inf.items(), key=lambda x: -x[1])[:4] or [(0, 1.0)]
    for k, (j, w) in enumerate(pairs):
        joints[i, k], values[i, k] = j, w
values /= values.sum(axis=1, keepdims=True)
attrs = dict(
    POSITION=accessor(pts, "<f4", 5126, "VEC3"),
    JOINTS_0=accessor(joints, "<u2", 5123, "VEC4"),
    WEIGHTS_0=accessor(values, "<f4", 5126, "VEC4"),
)
indices = accessor(wedges[faces].flatten(), "<u4", 5125, "SCALAR")
ibm = accessor(
    np.linalg.inv(worlds).transpose(0, 2, 1).reshape(-1, 16), "<f4", 5126, "MAT4"
)
nodes.append(dict(name="SK_HunPole", mesh=0, skin=0))
doc = dict(
    asset=dict(version="2.0"),
    buffers=[dict(byteLength=len(raw))],
    bufferViews=views,
    accessors=accessors,
    meshes=[
        dict(name="SK_HunPole", primitives=[dict(attributes=attrs, indices=indices)])
    ],
    nodes=nodes,
    skins=[
        dict(
            name="Hun",
            joints=list(range(len(names))),
            skeleton=0,
            inverseBindMatrices=ibm,
        )
    ],
    scenes=[dict(nodes=[0, len(names)])],
    scene=0,
)
header = json.dumps(doc).encode()
header += b" " * ((-len(header)) % 4)
raw.extend(bytes((-len(raw)) % 4))
(OUT / "SK_HunPole.glb").write_bytes(
    struct.pack("<4sII", b"glTF", 2, 28 + len(header) + len(raw))
    + struct.pack("<I4s", len(header), b"JSON")
    + header
    + struct.pack("<I4s", len(raw), b"BIN\0")
    + raw
)
(OUT / "bones.json").write_text(json.dumps(names))
print(len(names), "deform bones", len(pts), "vertices")
