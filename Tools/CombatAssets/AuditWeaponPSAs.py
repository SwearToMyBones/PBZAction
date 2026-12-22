"""Audit all .psa files referenced by one or more Reference/PBZ_Combat/Weapons/*_spec.json files:
- 3-anchor hand ownership (R/L/P) & max held hand distance
- Root motion total displacement & forward travel
- Blade clearance check (tip along wr+Z vs head/chest)."""

import json
import math
import struct
import sys
from pathlib import Path

PROJECT = Path(r"e:\dsh\PhantomZeroAction")


def audit_psa_full(path: Path, blade_len: float = 150.0):
    raw = path.read_bytes()
    ch, off = {}, 0
    while off + 32 <= len(raw):
        n, _, sz, cnt = struct.unpack_from("<20siii", raw, off)
        off += 32
        ch[n.rstrip(b"\0")] = (off, sz, cnt)
        off += sz * cnt
    bo, bs, bc = ch[b"BONENAMES"]
    names = [raw[bo + i * bs : bo + i * bs + 64].split(b"\0")[0].decode("utf-8", "ignore") for i in range(bc)]
    pars = [struct.unpack_from("<i", raw, bo + i * bs + 72)[0] for i in range(bc)]
    nmap = {n.lower(): i for i, n in enumerate(names)}
    ko, ks, kt = ch[b"ANIMKEYS"]
    frames = kt // bc

    def qm(a, b):
        ax, ay, az, aw = a
        bx, by, bz, bw = b
        return (
            aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz,
        )

    def qc(q):
        return (-q[0], -q[1], -q[2], q[3])

    def qr(q, v):
        r = qm(qm(q, (v[0], v[1], v[2], 0.0)), qc(q))
        return r[:3]

    def va(a, b):
        return (a[0] + b[0], a[1] + b[1], a[2] + b[2])

    def vs(a, b):
        return (a[0] - b[0], a[1] - b[1], a[2] - b[2])

    def vl(a):
        return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])

    def lxf(j, f):
        x, y, z, qx, qy, qz, qw, _ = struct.unpack_from("<8f", raw, ko + (f * bc + j) * ks)
        return (x, -y, z), (qx, -qy, qz, -qw if j == 0 else qw)

    def chain(j):
        c = []
        cur = j
        while True:
            c.append(cur)
            p = pars[cur]
            if p < 0 or p == cur:
                break
            cur = p
        c.reverse()
        return c

    def ev(ch_, f):
        wp, wq = (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0)
        for i in ch_:
            lp, lq = lxf(i, f)
            wp = va(wp, qr(wq, lp))
            wq = qm(wq, lq)
        return wp, wq

    c_wr = chain(nmap["weapon_r"])
    c_hr = chain(nmap["hand_r"])
    c_hl = chain(nmap["hand_l"])
    c_rt = chain(nmap["root"])
    c_sp = chain(nmap["spine_03"]) if "spine_03" in nmap else chain(nmap["pelvis"])

    n_r = n_l = n_p = 0
    max_hd = 0.0
    p0, _ = ev(c_rt, 0)
    p_end, _ = ev(c_rt, frames - 1)
    rm_dist = vl(vs(p_end, p0))
    max_rm = 0.0
    min_chest_dist = 999.0

    for f in range(frames):
        prt, _ = ev(c_rt, f)
        max_rm = max(max_rm, vl(vs(prt, p0)))
        pwr, qwr = ev(c_wr, f)
        phr, _ = ev(c_hr, f)
        phl, _ = ev(c_hl, f)
        psp, _ = ev(c_sp, f)
        dr = vl(vs(pwr, phr))
        dl = vl(vs(pwr, phl))
        if dr <= dl and dr <= 24.0:
            n_r += 1
            max_hd = max(max_hd, dr)
        elif dl <= 24.0:
            n_l += 1
            max_hd = max(max_hd, dl)
        else:
            n_p += 1
        # Check distance from chest (spine_03) to blade segment (pwr -> pwr + wr_z * blade_len)
        bz = qr(qwr, (0.0, 0.0, 1.0))
        rel = vs(psp, pwr)
        t = max(0.0, min(blade_len, rel[0] * bz[0] + rel[1] * bz[1] + rel[2] * bz[2]))
        closest = (pwr[0] + bz[0] * t, pwr[1] + bz[1] * t, pwr[2] + bz[2] * t)
        min_chest_dist = min(min_chest_dist, vl(vs(psp, closest)))

    return {
        "frames": frames,
        "R": n_r,
        "L": n_l,
        "P": n_p,
        "max_hd": max_hd,
        "rm_end": rm_dist,
        "rm_max": max_rm,
        "min_chest": min_chest_dist,
    }


if __name__ == "__main__":
    keys = sys.argv[1:] or ["ChiRen", "BaiYing"]
    for wk in keys:
        sp = json.loads((PROJECT / f"Reference/PBZ_Combat/Weapons/{wk}_spec.json").read_text(encoding="utf-8"))
        zb = sp["mesh_r"]["bounds"].get("z", [0, 150])
        blade_len = float(zb[1])
        print(f"\n=== AUDIT {wk} (blade_z={zb}) ===")
        for slot, v in sp["slots"].items():
            a = audit_psa_full(Path(v["psa"]), blade_len)
            flag = " [HEAVY_RM]" if a["rm_max"] > 350.0 else ""
            flag += " [TOSS_P]" if a["P"] > 0 else ""
            flag += " [SWITCH_L]" if a["L"] > 0 else ""
            print(
                f"  {slot:15s} {v['anim_stem']:32s} {a['frames']:3d}f | "
                f"R={a['R']:3d} L={a['L']:3d} P={a['P']:3d} maxHD={a['max_hd']:4.1f}cm "
                f"RM={a['rm_end']:5.0f}/{a['rm_max']:5.0f}cm chest>={a['min_chest']:4.1f}cm{flag}"
            )
