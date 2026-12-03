#!/usr/bin/env python3
"""Generate tests/v3/mirror/mirror-sample.gltf.

The model is deliberately self-contained (embedded base64 buffer, no external
files) and exercises what tg3_mirror_model_x() must get right:

  * one mesh referenced by two nodes (shared geometry),
  * an asymmetric, non-planar triangle carrying POSITION / NORMAL / TANGENT
    (VEC4 with handedness) and one morph target,
  * a TRS root node and a matrix child node,
  * a two-joint skin with inverse bind matrices,
  * STEP / LINEAR / CUBICSPLINE animation tracks (positions, a rotation
    quaternion, scales and morph weights).

Run from the repo root: python3 tests/v3/mirror/gen_mirror_sample.py
"""
import base64
import json
import math
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))


def f32(values):
    return b"".join(struct.pack("<%df" % len(v), *v) for v in values)


def u16(values):
    return struct.pack("<%dH" % len(values), *values)


class Builder:
    def __init__(self):
        self.blob = bytearray()
        self.views = []
        self.accessors = []

    def view(self, data, target=None, stride=None):
        off = len(self.blob)
        entry = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
        if target is not None:
            entry["target"] = target
        if stride is not None:
            entry["byteStride"] = stride
        self.views.append(entry)
        self.blob.extend(data)
        self.blob.extend(b"\x00" * ((-len(self.blob)) % 4))
        return len(self.views) - 1

    def acc(self, view, count, type_, ctype=5126, mins=None, maxs=None, byte_offset=0):
        entry = {
            "bufferView": view,
            "byteOffset": byte_offset,
            "componentType": ctype,
            "count": count,
            "type": type_,
        }
        if mins is not None:
            entry["min"] = mins
            entry["max"] = maxs
        self.accessors.append(entry)
        return len(self.accessors) - 1


b = Builder()

# Four vertices of a non-planar, asymmetric quad (two triangles).
positions = [
    (0.0, 0.0, 0.0),
    (2.0, 0.0, 0.1),
    (2.0, 3.0, 1.3),
    (0.0, 3.0, 0.4),
]
normals = [(0.0, 0.0, 1.0)] * 4
tangents = [(1.0, 0.0, 0.0, 1.0), (0.0, 1.0, 0.0, -1.0),
            (1.0, 0.0, 0.0, 1.0), (0.0, 1.0, 0.0, -1.0)]
morph = [(0.0, 0.0, 0.2), (0.1, 0.0, 0.2), (0.0, 0.15, 0.2), (0.1, 0.15, 0.2)]
joints = [(0, 0, 0, 0), (1, 0, 0, 0), (0, 1, 0, 0), (1, 1, 0, 0)]
weights = [(0.75, 0.25, 0.0, 0.0)] * 4
# Deliberately "reversed" winding for the second triangle so a naive mirror
# would flip its front face.
indices = [0, 1, 2, 0, 3, 2]

v_pos = b.view(f32(positions), 34962)
v_nrm = b.view(f32(normals), 34962)
v_tan = b.view(f32(tangents), 34962)
v_mor = b.view(f32(morph), 34962)
v_jw = b.view(u16([j for jj in joints for j in jj]), 34962)
v_ww = b.view(f32([[c for c in w] for w in weights]), 34962)
v_idx = b.view(u16(indices), 34963)

a_pos = b.acc(v_pos, 4, "VEC3",
              mins=[min(p[i] for p in positions) for i in range(3)],
              maxs=[max(p[i] for p in positions) for i in range(3)])
a_nrm = b.acc(v_nrm, 4, "VEC3")
a_tan = b.acc(v_tan, 4, "VEC4")
a_mor = b.acc(v_mor, 4, "VEC3", mins=[0, 0, 0], maxs=[0.1, 0.15, 0.2])
a_jw = b.acc(v_jw, 4, "VEC4", 5123)
a_ww = b.acc(v_ww, 4, "VEC4")
a_idx = b.acc(v_idx, 6, "SCALAR", 5123)


def quat_y(angle):
    return [0.0, math.sin(angle / 2.0), 0.0, math.cos(angle / 2.0)]


# CUBICSPLINE rotation: times [0, 1, 2]; per key (in-tangent, value, out-tangent)
times_rot = [0.0, 1.0, 2.0]
rot_keys = [quat_y(t) for t in (0.0, 0.6, 1.1)]
rot_out = [k for q in rot_keys for k in ([0.0, 0.0, 0.0, 0.0], q, [0.0, 0.1, 0.0, 0.0])]
v_time = b.view(f32([[t] for t in times_rot]))
a_time = b.acc(v_time, 3, "SCALAR", mins=[0.0], maxs=[2.0])
v_rot = b.view(f32(rot_out))
a_rot = b.acc(v_rot, 9, "VEC4")

# LINEAR translation on the matrix node's TRS sibling (second mesh instance).
trans = [(0.0, 0.0, 0.0), (0.5, 1.0, 0.0), (1.0, 0.0, 0.5)]
v_tr = b.view(f32(trans))
a_tr = b.acc(v_tr, 3, "VEC3")

# STEP scale on a joint.
scales = [(1.0, 1.0, 1.0), (1.0, 2.0, 1.0), (1.0, 1.0, 1.0)]
v_sc = b.view(f32(scales))
a_sc = b.acc(v_sc, 3, "VEC3")

# CUBICSPLINE morph weights on the meshed (shared) nodes (1 target).
vw = b.view(f32([[0.0], [0.25], [0.0], [0.0], [0.75], [0.0]]))
a_wt = b.acc(vw, 6, "SCALAR")

# Two inverse bind matrices: translate -1 and +1 along X.
ibms = [
    (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 1),
    (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1),
]
v_ibm = b.view(f32([list(m) for m in ibms]))
a_ibm = b.acc(v_ibm, 2, "MAT4")

# Matrix node: rotation about Y plus translation (column-major).
matrix_node = [0.9, 0.0, -0.43589, 0.0,
               0.0, 1.0, 0.0, 0.0,
               0.43589, 0.0, 0.9, 0.0,
               -1.5, 0.5, 0.0, 1.0]

gltf = {
    "asset": {"version": "2.0", "generator": "tinygltf3-mirror-sample"},
    "scene": 0,
    "scenes": [{"nodes": [0]}],
    "nodes": [
        {"name": "root", "children": [1, 2, 3],
         "translation": [3.0, 0.25, -1.0],
         "rotation": quat_y(0.4), "scale": [1.0, 1.0, 1.0]},
        {"name": "skinned", "mesh": 0, "skin": 0, "translation": [0.0, 0.0, 1.0]},
        {"name": "static", "mesh": 0, "matrix": matrix_node},
        {"name": "joint0", "translation": [-1.0, 0.0, 0.0], "children": [4]},
        {"name": "joint1", "translation": [1.0, 0.0, 0.0]},
    ],
    "meshes": [{
        "name": "shared",
        "weights": [0.25],
        "primitives": [{
            "attributes": {
                "POSITION": a_pos, "NORMAL": a_nrm, "TANGENT": a_tan,
                "JOINTS_0": a_jw, "WEIGHTS_0": a_ww,
            },
            "indices": a_idx, "material": 0, "mode": 4,
            "targets": [{"POSITION": a_mor}],
        }],
    }],
    "materials": [{"name": "m", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.3, 0.2, 1.0]}}],
    "skins": [{"joints": [3, 4], "inverseBindMatrices": a_ibm, "skeleton": 0}],
    "animations": [{
        "name": "clip",
        "channels": [
            {"sampler": 0, "target": {"node": 0, "path": "rotation"}},
            {"sampler": 1, "target": {"node": 1, "path": "translation"}},
            {"sampler": 2, "target": {"node": 3, "path": "scale"}},
            {"sampler": 3, "target": {"node": 1, "path": "weights"}},
        ],
        "samplers": [
            {"input": a_time, "output": a_rot, "interpolation": "CUBICSPLINE"},
            {"input": a_time, "output": a_tr, "interpolation": "LINEAR"},
            {"input": a_time, "output": a_sc, "interpolation": "STEP"},
            {"input": a_time, "output": a_wt, "interpolation": "CUBICSPLINE"},
        ],
    }],
    "accessors": b.accessors,
    "bufferViews": b.views,
}
uri = "data:application/octet-stream;base64," + base64.b64encode(bytes(b.blob)).decode()
gltf["buffers"] = [{"byteLength": len(b.blob), "uri": uri}]

with open(os.path.join(HERE, "mirror-sample.gltf"), "w") as f:
    json.dump(gltf, f, indent=1)
print("wrote", os.path.join(HERE, "mirror-sample.gltf"), "buffer bytes", len(b.blob))
