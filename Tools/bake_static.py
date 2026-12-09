import json, struct, os, glob, sys

def load_glb(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'glTF'
    off = 12
    js = None; bins = None
    while off < len(d):
        clen, ctype = struct.unpack_from('<II', d, off)
        chunk = d[off+8:off+8+clen]
        if ctype == 0x4E4F534A:
            js = json.loads(chunk.decode('utf-8'))
        elif ctype == 0x004E4942:
            bins = chunk
        off += 8 + clen
    return js, bins

def get_accessor(js, bins, idx):
    a = js['accessors'][idx]
    bv = js['bufferViews'][a['bufferView']]
    base = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    ct = a['componentType']; typ = a['type']
    ncomp = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[typ]
    fmt = {5120: 'b', 5121: 'B', 5122: 'h', 5123: 'H', 5125: 'I', 5126: 'f'}[ct]
    size = struct.calcsize(fmt) * ncomp
    stride = bv.get('byteStride') or size
    out = []
    for i in range(a['count']):
        vals = struct.unpack_from('<' + fmt * ncomp, bins, base + i * stride)
        out.append(vals if ncomp > 1 else vals[0])
    return out

def mat_from_node(n):
    if 'matrix' in n:
        return list(n['matrix'])  # column-major
    t = n.get('translation', [0, 0, 0]); r = n.get('rotation', [0, 0, 0, 1]); s = n.get('scale', [1, 1, 1])
    x, y, z, w = r
    xx, yy, zz = x*x, y*y, z*z
    xy, xz, yz = x*y, x*z, y*z
    wx, wy, wz = w*x, w*y, w*z
    m = [
        (1-2*(yy+zz))*s[0], 2*(xy+wz)*s[0], 2*(xz-wy)*s[0], 0,
        2*(xy-wz)*s[1], (1-2*(xx+zz))*s[1], 2*(yz+wx)*s[1], 0,
        2*(xz+wy)*s[2], 2*(yz-wx)*s[2], (1-2*(xx+yy))*s[2], 0,
        t[0], t[1], t[2], 1,
    ]
    return m

def mul(a, b):  # column-major, a*b
    out = [0.0]*16
    for c in range(4):
        for r in range(4):
            s = 0.0
            for k in range(4):
                s += a[k*4+r] * b[c*4+k]
            out[c*4+r] = s
    return out

def apply(m, p):
    x, y, z = p
    return (m[0]*x+m[4]*y+m[8]*z+m[12],
            m[1]*x+m[5]*y+m[9]*z+m[13],
            m[2]*x+m[6]*y+m[10]*z+m[14])

def apply_dir(m, v):
    x, y, z = v
    return (m[0]*x+m[4]*y+m[8]*z,
            m[1]*x+m[5]*y+m[9]*z,
            m[2]*x+m[6]*y+m[10]*z)

def norm(v):
    l = (v[0]**2+v[1]**2+v[2]**2) ** 0.5 or 1.0
    return (v[0]/l, v[1]/l, v[2]/l)

def bake(src, dst):
    js, bins = load_glb(src)
    # world matrix of the mesh node
    parent = {}
    for i, n in enumerate(js['nodes']):
        for c in n.get('children', []):
            parent[c] = i
    mesh_node = next(i for i, n in enumerate(js['nodes']) if 'mesh' in n)
    chain = []
    cur = mesh_node
    while cur is not None:
        chain.append(cur); cur = parent.get(cur)
    M = None
    for idx in reversed(chain):
        m = mat_from_node(js['nodes'][idx])
        M = m if M is None else mul(M, m)
    prim = js['meshes'][0]['primitives'][0]
    attrs = prim['attributes']
    pos = get_accessor(js, bins, attrs['POSITION'])
    nrm = get_accessor(js, bins, attrs['NORMAL'])
    tan = get_accessor(js, bins, attrs['TANGENT']) if 'TANGENT' in attrs else None
    uv0 = get_accessor(js, bins, attrs['TEXCOORD_0']) if 'TEXCOORD_0' in attrs else None
    uv1 = get_accessor(js, bins, attrs['TEXCOORD_1']) if 'TEXCOORD_1' in attrs else None
    idx = get_accessor(js, bins, prim['indices'])

    pos = [apply(M, p) for p in pos]
    nrm = [norm(apply_dir(M, v)) for v in nrm]
    if tan:
        newt = []
        for t in tan:
            d = norm(apply_dir(M, (t[0], t[1], t[2])))
            newt.append((d[0], d[1], d[2], t[3]))
        tan = newt

    out = bytearray()
    bvs = []; accs = []
    def add_raw(data, target=None):
        while len(out) % 4: out.append(0)
        off = len(out); out.extend(data)
        bv = {'buffer': 0, 'byteOffset': off, 'byteLength': len(data)}
        if target: bv['target'] = target
        bvs.append(bv)
        return len(bvs) - 1
    def add_acc(vals, typ, ct, target, minmax=False):
        fmt = {5126: 'f', 5123: 'H', 5125: 'I'}[ct]
        ncomp = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[typ]
        flat = []
        for v in vals:
            if ncomp == 1: flat.append(v)
            else: flat.extend(v)
        data = struct.pack('<' + fmt * len(flat), *flat)
        bvi = add_raw(data, target)
        a = {'bufferView': bvi, 'componentType': ct, 'count': len(vals), 'type': typ}
        if minmax:
            mins = [min(v[i] for v in vals) for i in range(ncomp)]
            maxs = [max(v[i] for v in vals) for i in range(ncomp)]
            a['min'] = mins; a['max'] = maxs
        accs.append(a)
        return len(accs) - 1

    new_attrs = {}
    new_attrs['POSITION'] = add_acc(pos, 'VEC3', 5126, 34962, True)
    new_attrs['NORMAL'] = add_acc(nrm, 'VEC3', 5126, 34962)
    if tan: new_attrs['TANGENT'] = add_acc(tan, 'VEC4', 5126, 34962)
    if uv0: new_attrs['TEXCOORD_0'] = add_acc(uv0, 'VEC2', 5126, 34962)
    if uv1: new_attrs['TEXCOORD_1'] = add_acc(uv1, 'VEC2', 5126, 34962)
    new_idx = add_acc(idx, 'SCALAR', 5125, 34963)

    # images (embedded) keep bytes, remap bufferView index
    images = []
    for im in js.get('images', []):
        if 'bufferView' in im:
            bv = js['bufferViews'][im['bufferView']]
            data = bins[bv.get('byteOffset', 0): bv.get('byteOffset', 0)+bv['byteLength']]
            nbi = add_raw(bytes(data))
            images.append({'bufferView': nbi, 'mimeType': im.get('mimeType', 'image/png')})
        else:
            images.append(dict(im))

    newjs = {
        'asset': {'version': '2.0', 'generator': 'pbz-bake-static'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'mesh': 0, 'name': os.path.basename(dst).replace('_SM.glb', '')}],
        'meshes': [{'name': js['meshes'][0].get('name', 'mesh'),
                    'primitives': [{'attributes': new_attrs, 'indices': new_idx,
                                    'material': prim.get('material', 0)}]}],
    }
    for key in ('materials', 'textures', 'samplers'):
        if key in js: newjs[key] = js[key]
    if 'textures' in newjs:
        for t in newjs['textures']:
            pass
    if images: newjs['images'] = images
    newjs['accessors'] = accs
    newjs['bufferViews'] = bvs
    while len(out) % 4: out.append(0)
    newjs['buffers'] = [{'byteLength': len(out)}]

    js_bytes = json.dumps(newjs, separators=(',', ':')).encode('utf-8')
    while len(js_bytes) % 4: js_bytes += b' '
    binc = bytes(out)
    total = 12 + 8 + len(js_bytes) + 8 + len(binc)
    with open(dst, 'wb') as f:
        f.write(b'glTF' + struct.pack('<II', 2, total))
        f.write(struct.pack('<II', len(js_bytes), 0x4E4F534A)); f.write(js_bytes)
        f.write(struct.pack('<II', len(binc), 0x004E4942)); f.write(binc)
    return len(pos), len(idx)//3, len(binc)

root = r'E:\dsh\PhantomZeroAction\Reference\PBZ_Models'
for src in glob.glob(os.path.join(root, '*', '*.glb')):
    if src.endswith('_SM.glb'): continue
    dst = src[:-4] + '_SM.glb'
    v, t, sz = bake(src, dst)
    print(f"{os.path.basename(dst):46s} verts={v} tris={t} {sz/1048576:.1f}MB")
