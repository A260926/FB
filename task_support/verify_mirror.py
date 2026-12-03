#!/usr/bin/env python3
"""
verify_mirror.py — independent reference checker for task_support/mirror_demo.

Parses the GLB artifacts produced by mirror_demo.c (source.glb,
mirrored.glb, twice.glb) using only the Python standard library and its
own glTF accessor / animation / matrix / skinning math. It does NOT call
any TinyGLTF code.

Checks, at keyframes and intermediate times:
  * every node world matrix of mirrored.glb is R * M * R with
    R = diag(-1,1,1) relative to source.glb;
  * positions/normals/tangents/sparse data/index winding/IBMs are mapped
    exactly as specified;
  * the triangle normal recomputed from the rewound indices matches the
    reflected face normal;
  * independently sampled skin vertices are reflected in world space;
  * twice.glb matches source.glb (mirror is involutive).

Usage: python3 verify_mirror.py source.glb mirrored.glb twice.glb
Exit code 0 = all checks passed.
"""

import json
import math
import struct
import sys

TIMES = [0.0, 0.23, 0.5, 0.71, 1.0]
TOL = 2e-4

CT_SIZE = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5124: 4, 5125: 4,
           5126: 4, 5130: 8}
CT_FMT = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5124: "i",
          5125: "I", 5126: "f", 5130: "d"}
TYPE_N = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4,
          "MAT2": 4, "MAT3": 9, "MAT4": 16}

failures = 0
checks = 0


def ck(cond, msg):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print("  [PY-FAIL] " + msg)


def approx(a, b, tol=TOL):
    return abs(a - b) <= tol * max(1.0, abs(a), abs(b)) + 1e-12


# ---------------------------------------------------------------- GLB I/O

def load_glb(path):
    with open(path, "rb") as f:
        d = f.read()
    ck(d[:4] == b"glTF", "%s: bad GLB magic" % path)
    ver, total = struct.unpack_from("<II", d, 4)
    ck(ver == 2 and total == len(d), "%s: GLB header version/size" % path)
    off = 12
    gltf = None
    binbuf = b""
    while off + 8 <= len(d):
        clen, ctype = struct.unpack_from("<I4s", d, off)
        off += 8
        data = d[off:off + clen]
        off += clen
        if ctype == b"JSON":
            gltf = json.loads(data.rstrip(b" "))
        elif ctype == b"BIN\x00":
            binbuf = data
    ck(gltf is not None and len(binbuf) > 0, "%s: JSON+BIN chunks" % path)
    return gltf, binbuf


def read_accessor(g, binbuf, ai):
    """Materialize an accessor as a list of rows (sparse overrides
    applied, byteStride respected)."""
    a = g["accessors"][ai]
    nc = TYPE_N[a["type"]]
    ct = a["componentType"]
    cs = CT_SIZE[ct]
    fmt = CT_FMT[ct]
    count = a["count"]
    rows = [[0.0] * nc for _ in range(count)]

    override = {}
    sparse_values = None
    sp = a.get("sparse")
    if sp:
        si = g["bufferViews"][sp["indices"]["bufferView"]]
        sio = si.get("byteOffset", 0) + sp["indices"].get("byteOffset", 0)
        sict = sp["indices"]["componentType"]
        sics = CT_SIZE[sict]
        sifmt = CT_FMT[sict]
        for k in range(sp["count"]):
            idx = struct.unpack_from("<" + sifmt, binbuf, sio + k * sics)[0]
            override[idx] = k
        sv = g["bufferViews"][sp["values"]["bufferView"]]
        svo = sv.get("byteOffset", 0) + sp["values"].get("byteOffset", 0)
        sparse_values = []
        for k in range(sp["count"]):
            sparse_values.append(
                list(struct.unpack_from("<%d%s" % (nc, fmt), binbuf,
                                         svo + k * cs * nc)))

    base = None
    stride = cs * nc
    if "bufferView" in a:
        bv = g["bufferViews"][a["bufferView"]]
        base = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        stride = bv.get("byteStride", 0) or cs * nc

    for i in range(count):
        if i in override:
            rows[i] = list(sparse_values[override[i]])
        elif base is not None:
            p = base + i * stride
            rows[i] = list(struct.unpack_from("<%d%s" % (nc, fmt),
                                               binbuf, p))
    return rows


# ---------------------------------------------------------------- math

def m4_id():
    m = [0.0] * 16
    m[0] = m[5] = m[10] = m[15] = 1.0
    return m


def m4_mul(a, b):
    r = [0.0] * 16
    for c in range(4):
        for rr in range(4):
            r[c * 4 + rr] = sum(a[k * 4 + rr] * b[c * 4 + k]
                                 for k in range(4))
    return r


def m4_trs(t, q, s):
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w)
    if n > 1e-12:
        x, y, z, w = x / n, y / n, z / n, w / n
    m = [0.0] * 16
    m[0] = (1 - 2 * (y * y + z * z)) * s[0]
    m[1] = (2 * (x * y + w * z)) * s[0]
    m[2] = (2 * (x * z - w * y)) * s[0]
    m[4] = (2 * (x * y - w * z)) * s[1]
    m[5] = (1 - 2 * (x * x + z * z)) * s[1]
    m[6] = (2 * (y * z + w * x)) * s[1]
    m[8] = (2 * (x * z + w * y)) * s[2]
    m[9] = (2 * (y * z - w * x)) * s[2]
    m[10] = (1 - 2 * (x * x + y * y)) * s[2]
    m[12], m[13], m[14], m[15] = t[0], t[1], t[2], 1.0
    return m


def r_conj(m):
    """R M R with R = diag(-1,1,1): flip column-major slots
    {1,2,3} (column 0 below row 0) and {4,8,12} (row 0 of
    columns 1..3)."""
    r = list(m)
    for k in (1, 2, 3, 4, 8, 12):
        r[k] = -r[k]
    return r


def m4_point(m, p):
    x, y, z = p
    w = m[3] * x + m[7] * y + m[11] * z + m[15]
    ox = m[0] * x + m[4] * y + m[8] * z + m[12]
    oy = m[1] * x + m[5] * y + m[9] * z + m[13]
    oz = m[2] * x + m[6] * y + m[10] * z + m[14]
    if abs(w) > 1e-15:
        ox, oy, oz = ox / w, oy / w, oz / w
    return [ox, oy, oz]


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]]


def norm(v):
    l = math.sqrt(sum(c * c for c in v))
    return [c / l for c in v] if l > 1e-15 else v


# ---------------------------------------------------------------- animation

def sample_channel(g, binbuf, ai, chi, t):
    an = g["animations"][ai]
    ch = an["channels"][chi]
    sm = an["samplers"][ch["sampler"]]
    path = ch["target"]["path"]
    nc = 4 if path == "rotation" else 3
    times = [r[0] for r in read_accessor(g, binbuf, sm["input"])]
    vals = read_accessor(g, binbuf, sm["output"])
    interp = sm.get("interpolation", "LINEAR")
    n = len(times)

    if t <= times[0]:
        # Cubic output groups three VEC4 rows per key: inTan, value, outTan.
        if interp == "CUBICSPLINE":
            return list(vals[1][:nc])
        return list(vals[0][:nc])
    if t >= times[-1]:
        if interp == "CUBICSPLINE":
            # Last key block: [inTan, value, outTan] at rows 3(n-1)..+2.
            return list(vals[(n - 1) * 3 + 1][:nc])
        return list(vals[n - 1][:nc])

    seg = 0
    for i in range(n - 1):
        if times[i] <= t < times[i + 1]:
            seg = i
            break
        seg = i
    t0, t1 = times[seg], times[seg + 1]
    u = (t - t0) / (t1 - t0)
    dt = t1 - t0

    if interp == "CUBICSPLINE":
        v0 = vals[3 * seg + 1]
        o0 = vals[3 * seg + 2]
        v1 = vals[3 * (seg + 1) + 1]
        i1 = vals[3 * (seg + 1)]
        h00 = 2 * u ** 3 - 3 * u ** 2 + 1
        h10 = u ** 3 - 2 * u ** 2 + u
        h01 = -2 * u ** 3 + 3 * u ** 2
        h11 = u ** 3 - u ** 2
        return [h00 * v0[c] + h10 * dt * o0[c] +
                h01 * v1[c] + h11 * dt * i1[c] for c in range(nc)]
    if interp == "STEP":
        return list(vals[seg][:nc])
    return [vals[seg][c] + (vals[seg + 1][c] - vals[seg][c]) * u
            for c in range(nc)]


def eval_worlds(g, binbuf, t):
    poses = {}
    for ai, an in enumerate(g.get("animations", [])):
        for chi, ch in enumerate(an["channels"]):
            node = ch["target"].get("node")
            if node is None:
                continue
            path = ch["target"]["path"]
            poses.setdefault(node, {})[path] = sample_channel(
                g, binbuf, ai, chi, t)

    worlds = [None] * len(g["nodes"])

    def local_matrix(ni):
        n = g["nodes"][ni]
        if "matrix" in n:
            return list(n["matrix"])
        t = list(n.get("translation", [0, 0, 0]))
        q = list(n.get("rotation", [0, 0, 0, 1]))
        s = list(n.get("scale", [1, 1, 1]))
        p = poses.get(ni, {})
        if "translation" in p:
            t = p["translation"]
        if "rotation" in p:
            q = p["rotation"]
        if "scale" in p:
            s = p["scale"]
        return m4_trs(t, q, s)

    def walk(ni, parent):
        loc = local_matrix(ni)
        w = m4_mul(parent, loc) if parent else loc
        worlds[ni] = w
        for c in g["nodes"][ni].get("children", []):
            walk(c, w)

    scene = g.get("scene", 0)
    for root in g["scenes"][scene].get("nodes", []):
        walk(root, None)
    return worlds


# ---------------------------------------------------------------- checks

def check_geometry(gs, bs, gm, bm, tag):
    print("  [py] geometry vs %s" % tag)
    sp = read_accessor(gs, bs, 0)   # star POSITION
    mp = read_accessor(gm, bm, 0)
    for i in range(3):
        exp = [-sp[i][0], sp[i][1], sp[i][2]]
        ck(all(approx(mp[i][c], exp[c], 1e-6) for c in range(3)),
           "%s star POSITION[%d]" % (tag, i))

    sn = read_accessor(gs, bs, 1)
    mn = read_accessor(gm, bm, 1)
    for i in range(3):
        ck(approx(mn[i][0], -sn[i][0], 1e-6) and
           approx(mn[i][1], sn[i][1], 1e-6) and
           approx(mn[i][2], sn[i][2], 1e-6),
           "%s star NORMAL[%d]" % (tag, i))

    st = read_accessor(gs, bs, 2)
    mt = read_accessor(gm, bm, 2)
    for i in range(3):
        exp = [-st[i][0], st[i][1], st[i][2], -st[i][3]]
        ck(all(approx(mt[i][c], exp[c], 1e-6) for c in range(4)),
           "%s star TANGENT[%d]" % (tag, i))

    si = [r[0] for r in read_accessor(gs, bs, 3)]
    mi = [r[0] for r in read_accessor(gm, bm, 3)]
    ck(si == [0, 1, 2], "source star indices [0,1,2] (got %s)" % si)
    ck(mi == [2, 1, 0], "%s star indices rewound [2,1,0] (got %s)" % (tag, mi))

    # Face normal recomputed from mirrored positions + rewound order.
    p = [mp[i] for i in range(3)]
    e1 = [p[int(mi[1])][c] - p[int(mi[0])][c] for c in range(3)]
    e2 = [p[int(mi[2])][c] - p[int(mi[0])][c] for c in range(3)]
    ng = norm(cross(e1, e2))
    ps = [sp[i] for i in range(3)]
    o1 = [ps[1][c] - ps[0][c] for c in range(3)]
    o2 = [ps[2][c] - ps[0][c] for c in range(3)]
    nold = norm(cross(o1, o2))
    rno = [-nold[0], nold[1], nold[2]]
    dot = sum(ng[c] * rno[c] for c in range(3))
    ck(dot > 0.999999, "%s rewound face normal matches R(old) dot=%.8f"
       % (tag, dot))
    nn = read_accessor(gm, bm, 1)
    dot2 = sum(ng[c] * nn[0][c] for c in range(3))
    ck(dot2 > 0.999999, "%s rewound normal matches stored NORMAL dot=%.8f"
       % (tag, dot2))
    print("    [py] face normal old=(%.4f,%.4f,%.4f) new=(%.4f,%.4f,%.4f)"
          % (nold[0], nold[1], nold[2], ng[0], ng[1], ng[2]))

    # Sparse POSITION (accessor 8): effective values mapped by R.
    ss = read_accessor(gs, bs, 8)
    ms = read_accessor(gm, bm, 8)
    for i in range(3):
        exp = [-ss[i][0], ss[i][1], ss[i][2]]
        ck(all(approx(ms[i][c], exp[c], 1e-6) for c in range(3)),
           "%s sparse POSITION[%d] eff=%s got=%s"
           % (tag, i, exp, ms[i]))

    # IBM accessor 13: count 2 MAT4, each conjugated.
    sibm = read_accessor(gs, bs, 13)
    mibm = read_accessor(gm, bm, 13)
    ck(len(sibm) == 2 and len(mibm) == 2, "%s IBM count == 2" % tag)
    for k in range(2):
        exp = r_conj(sibm[k])
        ck(all(approx(mibm[k][c], exp[c], 1e-7) for c in range(16)),
           "%s IBM %d conjugated" % (tag, k))


def check_worlds(gs, bs, gm, bm, tag, reflect):
    for t in TIMES:
        ws = eval_worlds(gs, bs, t)
        wm = eval_worlds(gm, bm, t)
        ck(all(w is not None for w in ws), "%s t=%.2f all source nodes evaluated"
           % (tag, t))
        ck(all(w is not None for w in wm), "%s t=%.2f all mirror nodes evaluated"
           % (tag, t))
        for ni in range(len(gs["nodes"])):
            exp = r_conj(ws[ni]) if reflect else ws[ni]
            ck(all(approx(wm[ni][k], exp[k], 2e-4) for k in range(16)),
               "%s t=%.2f node %d %s"
               % (tag, t, ni, "R-conjugate" if reflect else "identical"))
    print("  [py] world matrices %s at times %s"
          % ("conjugated" if reflect else "restored", TIMES))


def check_skin(gs, bs, gm, bm):
    print("  [py] independent skinning")
    joints_s = read_accessor(gs, bs, 9)
    weights_s = read_accessor(gs, bs, 10)
    pos_s = read_accessor(gs, bs, 11)
    joints_m = read_accessor(gm, bm, 9)
    weights_m = read_accessor(gm, bm, 10)
    pos_m = read_accessor(gm, bm, 11)
    ibm_s = read_accessor(gs, bs, 13)
    ibm_m = read_accessor(gm, bm, 13)
    skin = gs["skins"][0]
    skin_m = gm["skins"][0]
    ck(skin_m["joints"] == skin["joints"] == [6, 7], "joint order [6,7]")

    for t in TIMES:
        ws = eval_worlds(gs, bs, t)
        wm = eval_worlds(gm, bm, t)
        for v in range(4):
            ss = [0.0, 0.0, 0.0]
            sm = [0.0, 0.0, 0.0]
            wsum_s = wsum_m = 0.0
            for k in range(4):
                wv_s = weights_s[v][k]
                wv_m = weights_m[v][k]
                if wv_s <= 0 and wv_m <= 0:
                    continue
                ji = int(joints_s[v][k])
                jim = int(joints_m[v][k])
                node_s = skin["joints"][ji]
                node_m = skin_m["joints"][jim]
                sk_s = m4_mul(ws[node_s], ibm_s[ji])
                sk_m = m4_mul(wm[node_m], ibm_m[jim])
                ps = m4_point(sk_s, pos_s[v])
                pm = m4_point(sk_m, pos_m[v])
                for c in range(3):
                    ss[c] += wv_s * ps[c]
                    sm[c] += wv_m * pm[c]
                wsum_s += wv_s
                wsum_m += wv_m
            if wsum_s > 1e-9:
                ss = [c / wsum_s for c in ss]
            if wsum_m > 1e-9:
                sm = [c / wsum_m for c in sm]
            if t == 0.0:
                ck(all(approx(ss[c], pos_s[v][c], 1e-4) for c in range(3)),
                   "py t=0 skin V%d reproduces bind %s got %s"
                   % (v, pos_s[v], ss))
            exp = [-ss[0], ss[1], ss[2]]
            ck(all(approx(sm[c], exp[c], 2e-4) for c in range(3)),
               "py t=%.2f skin V%d reflected src=%s mir=%s"
               % (t, v, [round(x, 4) for x in ss],
                  [round(x, 4) for x in sm]))
            if v == 1 and t in (0.5, 0.71):
                print("    [py] t=%.2f skin V1 src=%s mir=%s"
                      % (t, [round(x, 4) for x in ss],
                         [round(x, 4) for x in sm]))


def main():
    if len(sys.argv) != 4:
        print("usage: verify_mirror.py source.glb mirrored.glb twice.glb")
        return 2
    gs, bs = load_glb(sys.argv[1])
    gm, bm = load_glb(sys.argv[2])
    gt, bt = load_glb(sys.argv[3])

    print("== verify_mirror.py independent checks ==")
    check_geometry(gs, bs, gm, bm, "mirrored")
    check_worlds(gs, bs, gm, bm, "mirrored", reflect=True)
    check_skin(gs, bs, gm, bm)

    # Double mirror restores the source.
    print("  [py] double-mirror restoration")
    check_worlds(gs, bs, gt, bt, "twice", reflect=False)
    for ai in (0, 2, 3, 8, 13, 15):
        a = read_accessor(gs, bs, ai)
        b = read_accessor(gt, bt, ai)
        ck(len(a) == len(b), "twice accessor %d row count" % ai)
        for i in range(len(a)):
            ck(all(approx(a[i][c], b[i][c], 1e-8)
                   for c in range(len(a[i]))),
               "twice accessor %d row %d restored" % (ai, i))

    print("\n== python checks: %d, failures: %d ==" % (checks, failures))
    if failures:
        print("VERIFY_MIRROR_FAIL")
        return 1
    print("VERIFY_MIRROR_PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
