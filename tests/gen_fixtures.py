#!/usr/bin/env python3 -I
"""Generate tests/task_fixtures_data.h with self-contained glTF 2.0 JSON
fixtures (data-URI buffers) for tests/task_cases.c.

Run from the repository root:  python3 -I tests/gen_fixtures.py .
The script only writes the generated header; all binary curve bytes are
built here with explicit little-endian encoding.
"""
import base64
import json
import math
import os
import struct
import sys


def f32(x):
    return struct.pack("<f", x)


def u16(x):
    return struct.pack("<H", x & 0xFFFF)


class BinBuilder:
    """Accumulates one buffer and records bufferView descriptors."""

    def __init__(self):
        self.data = bytearray()
        self.views = []  # dict(offset, length, stride)

    def add(self, payload, stride=0):
        off = len(self.data)
        self.data += payload
        idx = len(self.views)
        self.views.append({"offset": off, "length": len(payload), "stride": stride})
        return idx

    def uri(self):
        return ("data:application/octet-stream;base64,"
                + base64.b64encode(bytes(self.data)).decode("ascii"))

    def view_json(self):
        out = []
        for v in self.views:
            d = {"buffer": 0, "byteOffset": v["offset"], "byteLength": v["length"]}
            if v["stride"]:
                d["byteStride"] = v["stride"]
            out.append(d)
        return out


def pointer_channel(sampler_idx, pointer, node=None, path="pointer"):
    target = {"path": path,
              "extensions": {"KHR_animation_pointer": {"pointer": pointer}}}
    if node is not None:
        target["node"] = node
    return {"sampler": sampler_idx, "target": target}


def build_gltf(binb, accessors, samplers, channels, materials=None,
               cameras=None, extra_top=None, ext_used=True, nodes=None):
    g = {"asset": {"version": "2.0", "generator": "task_cases generator"}}
    if ext_used:
        g["extensionsUsed"] = ["KHR_animation_pointer"]
    g["buffers"] = [{"uri": binb.uri(), "byteLength": len(binb.data)}]
    g["bufferViews"] = binb.view_json()
    g["accessors"] = accessors
    if nodes is not None:
        g["nodes"] = nodes
    if materials is not None:
        g["materials"] = materials
    if cameras is not None:
        g["cameras"] = cameras
    if samplers is not None:
        g["animations"] = [{"samplers": samplers, "channels": channels}]
    if extra_top:
        g.update(extra_top)
    return json.dumps(g, separators=(",", ":"), ensure_ascii=True)


def acc(bv, ct, count, typ, normalized=False, byte_offset=0, sparse=None):
    a = {"componentType": ct, "count": count, "type": typ}
    if bv is not None:
        a["bufferView"] = bv
    if byte_offset:
        a["byteOffset"] = byte_offset
    if normalized:
        a["normalized"] = True
    if sparse is not None:
        a["sparse"] = sparse
    return a


def split_clips(doc, samplers, channels):
    """Replace the single combined animation with one clip per sampler.

    Each split clip owns exactly one sampler, so its channel must reference
    local sampler index 0 regardless of the original global index.
    """
    clips = []
    for i in range(len(samplers)):
        ch = dict(channels[i])
        ch["sampler"] = 0
        clips.append({"samplers": [samplers[i]], "channels": [ch]})
    doc["animations"] = clips
    return json.dumps(doc, separators=(",", ":"), ensure_ascii=True)


# ---------------------------------------------------------------------------
# Fixture 1: M_CURVES -- normalized LINEAR vec4 color, CUBICSPLINE scalar
# roughness with dt=2 tangent scaling, STEP scalar roughness. Three clips.
# ---------------------------------------------------------------------------

def fixture_curves():
    b = BinBuilder()
    t3 = b.add(f32(0.0) + f32(1.0) + f32(2.0))
    col = b.add(bytes([255, 0, 0, 255, 128, 64, 32, 255,
                       255, 255, 255, 255]))
    t2 = b.add(f32(0.0) + f32(2.0))
    cubic = b.add(f32(0.0) + f32(0.2) + f32(0.4) +
                  f32(0.2) + f32(0.8) + f32(0.0))
    t3b = b.add(f32(0.0) + f32(1.0) + f32(2.0))
    step = b.add(f32(0.1) + f32(0.5) + f32(0.9))

    accessors = [
        acc(t3, 5126, 3, "SCALAR"),
        acc(col, 5121, 3, "VEC4", normalized=True),
        acc(t2, 5126, 2, "SCALAR"),
        acc(cubic, 5126, 6, "SCALAR"),
        acc(t3b, 5126, 3, "SCALAR"),
        acc(step, 5126, 3, "SCALAR"),
    ]
    samplers = [
        {"input": 0, "output": 1, "interpolation": "LINEAR"},
        {"input": 2, "output": 3, "interpolation": "CUBICSPLINE"},
        {"input": 4, "output": 5, "interpolation": "STEP"},
    ]
    channels = [
        pointer_channel(0, "/materials/0/pbrMetallicRoughness/baseColorFactor"),
        pointer_channel(1, "/materials/0/pbrMetallicRoughness/roughnessFactor"),
        pointer_channel(2, "/materials/0/pbrMetallicRoughness/roughnessFactor"),
    ]
    materials = [{
        "pbrMetallicRoughness": {
            "baseColorFactor": [1, 0, 0, 1],
            "metallicFactor": 0.2,
            "roughnessFactor": 0.25,
        }
    }]
    cameras = [{
        "type": "perspective",
        "perspective": {"yfov": math.pi / 2, "znear": 0.1, "zfar": 100,
                        "aspectRatio": 2.0},
    }]
    g = build_gltf(b, accessors, samplers, channels, materials, cameras)
    return split_clips(json.loads(g), samplers, channels)


# ---------------------------------------------------------------------------
# Fixture 2: M_SPARSE -- accessor with NO bufferView, all-zero base plus
# sparse index/value overrides.
# ---------------------------------------------------------------------------

def fixture_sparse():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0) + f32(2.0))
    idx = b.add(u16(0) + u16(2))
    vals = b.add(f32(0.3) + f32(0.9))

    sparse = {
        "count": 2,
        "indices": {"bufferView": idx, "componentType": 5123},
        "values": {"bufferView": vals},
    }
    accessors = [
        acc(t, 5126, 3, "SCALAR"),
        acc(None, 5126, 3, "SCALAR", sparse=sparse),
    ]
    samplers = [{"input": 0, "output": 1, "interpolation": "LINEAR"}]
    channels = [pointer_channel(0, "/materials/0/pbrMetallicRoughness/roughnessFactor")]
    materials = [{"pbrMetallicRoughness": {"roughnessFactor": 0.5}}]
    return build_gltf(b, accessors, samplers, channels, materials)


# ---------------------------------------------------------------------------
# Fixture 2b: M_SPARSE_BASE -- dense base accessor plus a sparse override.
# ---------------------------------------------------------------------------

def fixture_sparse_base():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0) + f32(2.0))            # bv0 times
    base = b.add(f32(0.1) + f32(0.1) + f32(0.1))         # bv1 dense base
    idx = b.add(u16(1))                                   # bv2 sparse indices
    vals = b.add(f32(0.7))                               # bv3 sparse values

    sparse = {
        "count": 1,
        "indices": {"bufferView": idx, "componentType": 5123},
        "values": {"bufferView": vals},
    }
    accessors = [
        acc(t, 5126, 3, "SCALAR"),
        acc(base, 5126, 3, "SCALAR", sparse=sparse),
    ]
    samplers = [{"input": 0, "output": 1, "interpolation": "LINEAR"}]
    channels = [pointer_channel(0, "/materials/0/pbrMetallicRoughness/roughnessFactor")]
    materials = [{"pbrMetallicRoughness": {"roughnessFactor": 0.1}}]
    return build_gltf(b, accessors, samplers, channels, materials)


# ---------------------------------------------------------------------------
# Fixture 3: M_STRIDE -- interleaved byteStride for a normalized VEC4 color
# and a SCALAR float roughness.
# ---------------------------------------------------------------------------

def fixture_stride():
    b = BinBuilder()
    t1 = b.add(f32(0.0) + f32(2.0))
    col_payload = (bytes([255, 255, 0, 255]) + b"\xaa\xaa\xaa\xaa" +
                   bytes([0, 255, 255, 255]) + b"\xbb\xbb\xbb\xbb")
    col = b.add(col_payload, stride=8)
    t2 = b.add(f32(0.0) + f32(2.0))
    rough_payload = f32(0.1) + f32(999.0) + f32(0.9) + f32(999.0)
    rough = b.add(rough_payload, stride=8)

    accessors = [
        acc(t1, 5126, 2, "SCALAR"),
        acc(col, 5121, 2, "VEC4", normalized=True),
        acc(t2, 5126, 2, "SCALAR"),
        acc(rough, 5126, 2, "SCALAR"),
    ]
    samplers = [
        {"input": 0, "output": 1, "interpolation": "LINEAR"},
        {"input": 2, "output": 3, "interpolation": "LINEAR"},
    ]
    channels = [
        pointer_channel(0, "/materials/0/pbrMetallicRoughness/baseColorFactor"),
        pointer_channel(1, "/materials/0/pbrMetallicRoughness/roughnessFactor"),
    ]
    materials = [{"pbrMetallicRoughness": {
        "baseColorFactor": [1, 1, 1, 1], "roughnessFactor": 0.5}}]
    g = build_gltf(b, accessors, samplers, channels, materials)
    return split_clips(json.loads(g), samplers, channels)


# ---------------------------------------------------------------------------
# Fixture 4: M_CAM -- two cameras (finite aspect=1; infinite + no aspect)
# with yfov LINEAR curves driving f to 2 and constant f=1.
# ---------------------------------------------------------------------------

def fixture_cam():
    y0 = struct.unpack("<f", f32(math.pi / 2))[0]
    y1 = struct.unpack("<f", f32(2.0 * math.atan(0.5)))[0]
    b = BinBuilder()
    t0 = b.add(f32(0.0) + f32(1.0))
    yv0 = b.add(f32(y0) + f32(y1))
    t1 = b.add(f32(0.0) + f32(1.0))
    yv1 = b.add(f32(y0) + f32(y0))

    accessors = [
        acc(t0, 5126, 2, "SCALAR"),
        acc(yv0, 5126, 2, "SCALAR"),
        acc(t1, 5126, 2, "SCALAR"),
        acc(yv1, 5126, 2, "SCALAR"),
    ]
    samplers = [
        {"input": 0, "output": 1, "interpolation": "LINEAR"},
        {"input": 2, "output": 3, "interpolation": "LINEAR"},
    ]
    channels = [
        pointer_channel(0, "/cameras/0/perspective/yfov"),
        pointer_channel(1, "/cameras/1/perspective/yfov"),
    ]
    materials = [{"pbrMetallicRoughness": {"roughnessFactor": 0.5}}]
    cameras = [
        {"type": "perspective",
         "perspective": {"yfov": math.pi / 2, "znear": 1.0, "zfar": 10.0,
                         "aspectRatio": 1.0}},
        {"type": "perspective",
         "perspective": {"yfov": math.pi / 2, "znear": 0.5}},
    ]
    g = build_gltf(b, accessors, samplers, channels, materials, cameras)
    return split_clips(json.loads(g), samplers, channels), y0, y1


# ---------------------------------------------------------------------------
# Fixture 5: M_BADVAL -- roughness curve ending at 1.5 (sample-time reject).
# ---------------------------------------------------------------------------

def fixture_badval():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0))
    r = b.add(f32(0.2) + f32(1.5))
    accessors = [acc(t, 5126, 2, "SCALAR"), acc(r, 5126, 2, "SCALAR")]
    samplers = [{"input": 0, "output": 1, "interpolation": "LINEAR"}]
    channels = [pointer_channel(0, "/materials/0/pbrMetallicRoughness/roughnessFactor")]
    materials = [{"pbrMetallicRoughness": {"roughnessFactor": 0.2}}]
    return build_gltf(b, accessors, samplers, channels, materials)


# ---------------------------------------------------------------------------
# Failure fixtures: each is a complete parseable glTF whose plan creation
# must be rejected for the named reason.
# ---------------------------------------------------------------------------

ONE_NODE = [{"name": "task-node-0"}]


def failure_base(pointer, *, node=None, path="pointer", interp="LINEAR",
                 out_ct=5126, out_type="SCALAR", out_norm=False,
                 out_count=2, out_payload=None, time_payload=None,
                 time_count=2, materials=None, cameras=None, channels=None,
                 samplers=None, ext_used=True, nodes=None):
    b = BinBuilder()
    if time_payload is None:
        time_payload = f32(0.0) + f32(1.0)
    tview = b.add(time_payload)
    if out_payload is None:
        out_payload = f32(0.5) + f32(0.5)
    oview = b.add(out_payload)
    accessors = [acc(tview, 5126, time_count, "SCALAR")]
    accessors.append(acc(oview, out_ct, out_count, out_type, normalized=out_norm))
    if samplers is None:
        samplers = [{"input": 0, "output": 1, "interpolation": interp}]
    if channels is None:
        channels = [pointer_channel(0, pointer, node=node, path=path)]
    mats = materials if materials is not None else [
        {"pbrMetallicRoughness": {"roughnessFactor": 0.5}}]
    return build_gltf(b, accessors, samplers, channels, mats, cameras,
                      ext_used=ext_used, nodes=nodes)


def fail_unknown_pointer():
    return failure_base("/materials/0/name")


def fail_bad_material_index():
    return failure_base("/materials/7/pbrMetallicRoughness/roughnessFactor")


def fail_leading_zero_material():
    return failure_base("/materials/00/pbrMetallicRoughness/roughnessFactor")


def fail_leading_zero_camera():
    cameras = [{"type": "perspective",
                "perspective": {"yfov": 1.0, "znear": 0.1}}]
    return failure_base("/cameras/01/perspective/yfov", cameras=cameras)


def fail_bad_camera_index():
    cameras = [{"type": "perspective",
                "perspective": {"yfov": 1.0, "znear": 0.1}}]
    return failure_base("/cameras/2/perspective/yfov", cameras=cameras)


def fail_pointer_with_node():
    return failure_base("/materials/0/pbrMetallicRoughness/roughnessFactor",
                        node=0, nodes=ONE_NODE,
                        materials=[{"pbrMetallicRoughness": {"roughnessFactor": 0.5}}])


def fail_path_not_pointer():
    return failure_base("/materials/0/pbrMetallicRoughness/roughnessFactor",
                        path="translation", node=0, nodes=ONE_NODE)


def fail_duplicate():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0))
    o1 = b.add(f32(0.2) + f32(0.8))
    o2 = b.add(f32(0.3) + f32(0.7))
    accessors = [acc(t, 5126, 2, "SCALAR"),
                 acc(o1, 5126, 2, "SCALAR"),
                 acc(o2, 5126, 2, "SCALAR")]
    samplers = [{"input": 0, "output": 1}, {"input": 0, "output": 2}]
    channels = [
        pointer_channel(0, "/materials/0/pbrMetallicRoughness/roughnessFactor"),
        pointer_channel(1, "/materials/0/pbrMetallicRoughness/roughnessFactor"),
    ]
    return build_gltf(b, accessors, samplers, channels,
                      [{"pbrMetallicRoughness": {"roughnessFactor": 0.5}}])


def fail_overlap_whole_component():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0))
    col = b.add(bytes([255, 0, 0, 255, 0, 255, 0, 255]))
    comp = b.add(f32(0.2) + f32(0.8))
    accessors = [acc(t, 5126, 2, "SCALAR"),
                 acc(col, 5121, 2, "VEC4", normalized=True),
                 acc(comp, 5126, 2, "SCALAR")]
    samplers = [{"input": 0, "output": 1}, {"input": 0, "output": 2}]
    channels = [
        pointer_channel(0, "/materials/0/pbrMetallicRoughness/baseColorFactor"),
        pointer_channel(1, "/materials/0/pbrMetallicRoughness/baseColorFactor/0"),
    ]
    return build_gltf(b, accessors, samplers, channels,
                      [{"pbrMetallicRoughness": {"baseColorFactor": [1, 0, 0, 1]}}])


def fail_overlap_reverse_order():
    doc = json.loads(fail_overlap_whole_component())
    doc["animations"][0]["channels"].reverse()
    return json.dumps(doc, separators=(",", ":"))


def fail_component_duplicate():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0))
    c1 = b.add(f32(0.1) + f32(0.9))
    c2 = b.add(f32(0.2) + f32(0.8))
    accessors = [acc(t, 5126, 2, "SCALAR"),
                 acc(c1, 5126, 2, "SCALAR"), acc(c2, 5126, 2, "SCALAR")]
    samplers = [{"input": 0, "output": 1}, {"input": 0, "output": 2}]
    channels = [
        pointer_channel(0, "/materials/0/pbrMetallicRoughness/baseColorFactor/1"),
        pointer_channel(1, "/materials/0/pbrMetallicRoughness/baseColorFactor/1"),
    ]
    return build_gltf(b, accessors, samplers, channels,
                      [{"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}}])


def fail_output_width_mismatch():
    return failure_base(
        "/materials/0/pbrMetallicRoughness/baseColorFactor",
        out_ct=5126, out_type="SCALAR", out_count=2,
        out_payload=f32(0.5) + f32(0.5),
        materials=[{"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}}])


def fail_component_vec4_output():
    return failure_base(
        "/materials/0/pbrMetallicRoughness/baseColorFactor/0",
        out_ct=5126, out_type="VEC4", out_count=2,
        out_payload=b"".join(f32(v) for v in (0.1, 0.2, 0.3, 0.4,
                                              0.5, 0.6, 0.7, 0.8)),
        materials=[{"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}}])


def fail_cubic_count():
    return failure_base(
        "/materials/0/pbrMetallicRoughness/roughnessFactor",
        interp="CUBICSPLINE", out_count=2,
        out_payload=f32(0.2) + f32(0.8))


def fail_cubic_width():
    return failure_base(
        "/materials/0/pbrMetallicRoughness/baseColorFactor",
        interp="CUBICSPLINE", out_ct=5126, out_type="SCALAR", out_count=6,
        out_payload=b"".join(f32(0.1 * i) for i in range(6)),
        materials=[{"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}}])


def fail_time_not_increasing():
    return failure_base(
        "/materials/0/pbrMetallicRoughness/roughnessFactor",
        time_payload=f32(0.0) + f32(2.0) + f32(1.0), time_count=3,
        out_count=3,
        out_payload=f32(0.1) + f32(0.5) + f32(0.9))


def fail_nonfinite_time():
    nan = struct.pack("<f", float("nan"))
    return failure_base(
        "/materials/0/pbrMetallicRoughness/roughnessFactor",
        time_payload=f32(0.0) + nan)


def fail_nonfinite_output():
    nan = struct.pack("<f", float("nan"))
    return failure_base(
        "/materials/0/pbrMetallicRoughness/roughnessFactor",
        out_payload=f32(0.5) + nan)


def fail_sparse_index_oob():
    b = BinBuilder()
    t = b.add(f32(0.0) + f32(1.0) + f32(2.0))
    idx = b.add(u16(5) + u16(0))
    vals = b.add(f32(0.3) + f32(0.9))
    sparse = {"count": 2,
              "indices": {"bufferView": 1, "componentType": 5123},
              "values": {"bufferView": 2}}
    accessors = [acc(t, 5126, 3, "SCALAR"),
                 acc(None, 5126, 3, "SCALAR", sparse=sparse)]
    samplers = [{"input": 0, "output": 1}]
    channels = [pointer_channel(0, "/materials/0/pbrMetallicRoughness/roughnessFactor")]
    return build_gltf(b, accessors, samplers, channels,
                      [{"pbrMetallicRoughness": {"roughnessFactor": 0.5}}])


def fail_missing_zfar_target():
    cameras = [{"type": "perspective",
                "perspective": {"yfov": 1.0, "znear": 0.1}}]
    return failure_base("/cameras/0/perspective/zfar", cameras=cameras)


def fail_missing_aspect_target():
    cameras = [{"type": "perspective",
                "perspective": {"yfov": 1.0, "znear": 0.1}}]
    return failure_base("/cameras/0/perspective/aspectRatio", cameras=cameras)


def fail_external_buffer():
    doc = json.loads(failure_base("/materials/0/pbrMetallicRoughness/roughnessFactor"))
    doc["buffers"] = [{"uri": "external-data.bin", "byteLength": 16}]
    return json.dumps(doc, separators=(",", ":"))


def fail_bad_pointer_escape():
    return failure_base("/materials/0/pbrMetallicRoughness/roughnessFactor~2")


def fail_pointer_no_leading_slash():
    return failure_base("materials/0/pbrMetallicRoughness/roughnessFactor")


def fail_malformed_json():
    return '{"asset": {"version": "2.0"}, "animations": [ NOT JSON '


def main():
    repo = sys.argv[1] if len(sys.argv) > 1 else "."
    out_path = os.path.join(repo, "tests", "task_fixtures_data.h")

    cam_json, y0, y1 = fixture_cam()
    fixtures = [
        ("TASK_FIX_CURVES", fixture_curves()),
        ("TASK_FIX_SPARSE", fixture_sparse()),
        ("TASK_FIX_SPARSE_BASE", fixture_sparse_base()),
        ("TASK_FIX_STRIDE", fixture_stride()),
        ("TASK_FIX_CAM", cam_json),
        ("TASK_FIX_BADVAL", fixture_badval()),
        ("TASK_FIX_FAIL_UNKNOWN", fail_unknown_pointer()),
        ("TASK_FIX_FAIL_BAD_MAT_INDEX", fail_bad_material_index()),
        ("TASK_FIX_FAIL_LEAD_MAT", fail_leading_zero_material()),
        ("TASK_FIX_FAIL_LEAD_CAM", fail_leading_zero_camera()),
        ("TASK_FIX_FAIL_BAD_CAM_INDEX", fail_bad_camera_index()),
        ("TASK_FIX_FAIL_NODE", fail_pointer_with_node()),
        ("TASK_FIX_FAIL_PATH", fail_path_not_pointer()),
        ("TASK_FIX_FAIL_DUP", fail_duplicate()),
        ("TASK_FIX_FAIL_OVERLAP", fail_overlap_whole_component()),
        ("TASK_FIX_FAIL_OVERLAP_REV", fail_overlap_reverse_order()),
        ("TASK_FIX_FAIL_COMP_DUP", fail_component_duplicate()),
        ("TASK_FIX_FAIL_WIDTH", fail_output_width_mismatch()),
        ("TASK_FIX_FAIL_COMP_WIDTH", fail_component_vec4_output()),
        ("TASK_FIX_FAIL_CUBIC_COUNT", fail_cubic_count()),
        ("TASK_FIX_FAIL_CUBIC_WIDTH", fail_cubic_width()),
        ("TASK_FIX_FAIL_TIME_ORDER", fail_time_not_increasing()),
        ("TASK_FIX_FAIL_NAN_TIME", fail_nonfinite_time()),
        ("TASK_FIX_FAIL_NAN_OUT", fail_nonfinite_output()),
        ("TASK_FIX_FAIL_SPARSE_OOB", fail_sparse_index_oob()),
        ("TASK_FIX_FAIL_NO_ZFAR", fail_missing_zfar_target()),
        ("TASK_FIX_FAIL_NO_ASPECT", fail_missing_aspect_target()),
        ("TASK_FIX_FAIL_EXTERNAL", fail_external_buffer()),
        ("TASK_FIX_FAIL_BAD_ESCAPE", fail_bad_pointer_escape()),
        ("TASK_FIX_FAIL_NO_SLASH", fail_pointer_no_leading_slash()),
        ("TASK_FIX_FAIL_BAD_JSON", fail_malformed_json()),
    ]

    with open(out_path, "w", encoding="ascii") as f:
        f.write("/* Generated by tests/gen_fixtures.py - do not edit. */\n")
        f.write("#ifndef TASK_FIXTURES_DATA_H\n#define TASK_FIXTURES_DATA_H\n\n")
        f.write("/* Each string is a complete self-contained glTF 2.0 JSON document\n")
        f.write(" * with data-URI buffers, loaded through tg3_property_plan_create. */\n\n")
        for name, text in fixtures:
            f.write("static const char %s[] = %s;\n\n" % (name, json.dumps(text)))
        f.write("#endif /* TASK_FIXTURES_DATA_H */\n")

    print("cam y0 f32 = %.17g" % y0)
    print("cam y1 f32 = %.17g" % y1)
    print("cam f at y0 = %.17g" % (1.0 / math.tan(y0 / 2.0)))
    print("cam f at y1 = %.17g" % (1.0 / math.tan(y1 / 2.0)))
    v0 = struct.unpack("<f", f32(0.2))[0]
    t_out = struct.unpack("<f", f32(0.4))[0]
    t_in = struct.unpack("<f", f32(0.2))[0]
    v1 = struct.unpack("<f", f32(0.8))[0]
    for tt, u in ((1.0, 0.5), (0.5, 0.25)):
        u2 = u * u
        u3 = u2 * u
        h00 = 2 * u3 - 3 * u2 + 1
        h10 = u3 - 2 * u2 + u
        h01 = -2 * u3 + 3 * u2
        h11 = u3 - u2
        r = h00 * v0 + h10 * (t_out * 2.0) + h01 * v1 + h11 * (t_in * 2.0)
        print("cubic t=%s ref = %.17g" % (tt, r))
    print("norm color mid:", (255 + 128) / 2 / 255, (0 + 64) / 2 / 255,
          (0 + 32) / 2 / 255)
    print("wrote", out_path, "fixtures", len(fixtures))


if __name__ == "__main__":
    main()
