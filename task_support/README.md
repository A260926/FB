# task_support — X-axis mirror feature for TinyGLTF v3 (C)

This directory contains the task-specific baseline smoke test and the
deliverable for the left-hand → right-hand glTF mirror conversion added to
`tiny_gltf_v3.h` / `tiny_gltf_v3.c`.

## Library API

```c
#include "tiny_gltf_v3.h"

tg3_model src;          /* already loaded with tg3_parse / tg3_parse_glb / ... */
tg3_model dst;          /* zero-initialized; receives an independent clone */
tg3_error_stack es;
tg3_mirror_options opt;

tg3_error_stack_init(&es);
tg3_mirror_options_init(&opt);

tg3_error_code rc = tg3_mirror_x(&src, &dst, &es, &opt);
if (rc != TG3_OK) {
    /* TG3_ERR_TRANSFORM_UNSUPPORTED (90) for Draco/meshopt/instancing/
     * animation-pointer, non-triangle modes, non-float spatial data,
     * conflicting shared accessors, missing payloads, ... */
    for (uint32_t i = 0; i < tg3_errors_count(&es); ++i)
        fprintf(stderr, "%s\n", tg3_errors_get(&es, i)->message);
    return;
}

/* dst owns a fresh arena and copied buffer bytes; src is untouched and
 * stays usable for other exports. Serialize dst normally: */
tg3_write_to_file(&dst, &es, "right_hand.glb", strlen("right_hand.glb"), NULL);
tg3_model_free(&dst);
tg3_model_free(&src);
```

`tg3_mirror_x_inplace(model, errors, options)` is the same transform on a
loaded model in place (no clone). `tg3_mirror_x(..., dst == src, ...)`
delegates to the in-place variant.

### What the transform does

Reflection `R = diag(-1, 1, 1)` (asset X negated; mirror across the YZ
plane) is **baked into the data**, never attached as a negative root
scale:

| Data | Mapping |
| --- | --- |
| Triangle indices | swap index 0 ↔ 2 of every `[a,b,c]` triangle (winding reversal) |
| `POSITION` / `NORMAL` (float VEC3) | `(x,y,z) → (-x,y,z)` |
| morph `POSITION` / `NORMAL` / `TANGENT` deltas (VEC3) | `(x,y,z) → (-x,y,z)` |
| `TANGENT` (float VEC4) | `(tx,ty,tz,w) → (-tx,ty,tz,-w)` (chirality) |
| Node TRS translation | `t → R t` (negate X) |
| Node rotation quaternion | `(x,y,z,w) → (x,-y,-z,w)` = quaternion of `R Q R` |
| Node `matrix` / skin inverse-bind `MAT4` | `M → R M R` (column-major sign slots `{1,2,3,4,8,12}`) |
| Animation `translation` output | same VEC3 map |
| Animation `rotation` output (STEP/LINEAR/CUBICSPLINE) | same quaternion map on **every** VEC4 group, including CUBICSPLINE in/out tangents; no normalization or key sign-canonicalization |
| Animation `scale` / `weights`, time inputs | unchanged (`R S R = S` for diagonal scale) |
| accessor `min`/`max` of mapped accessors | remapped through the same sign map |

Sparse accessors transform both the dense base and the sparse override
values (sparse index winding is re-anchored under the permutation too);
byte-strided/interleaved accessors are addressed through their full
offset/stride layout. An accessor shared by semantics requiring the same
map is transformed exactly once; incompatible shared usage is an explicit
error rather than silent corruption. Joint order is preserved. Every map
is a sign flip or index permutation, so mirroring twice restores the
original geometry and matrices exactly.

Unsupported structures return `TG3_ERR_TRANSFORM_UNSUPPORTED` with a
diagnostic: `KHR_draco_mesh_compression`, `EXT_meshopt_compression`,
`EXT_mesh_gpu_instancing`, `KHR_animation_pointer`, non-`TRIANGLES`
primitives, non-float32 `POSITION`/`NORMAL`/`TANGENT`, unknown animation
paths/interpolations, and missing/out-of-bounds payloads.

## Verification

```bash
# Provided baseline smoke test (task scaffold):
bash task_support/run.sh

# Full feature showcase + independent checks (builds the demo, writes
# source/mirrored/twice GLBs and a mirrored embedded glTF under
# task_support/output/, runs 2400+ C checks and the stdlib Python checker):
bash task_support/mirror_check.sh

# Canonical library unit tester (also wired into tests/Makefile):
make -C tests tester_v3_mirror && ./tests/tester_v3_mirror
make -C tests run      # runs all five C testers
```

* `mirror_demo.c` hand-builds a self-contained GLB with a mesh shared by
  two nodes, an asymmetric indexed tangent triangle in an interleaved
  bufferView, morph targets, an unindexed triangle, a sparse POSITION
  accessor, a two-joint skinned arm with MAT4 inverse bind matrices, TRS
  + matrix nodes, and STEP/LINEAR/CUBICSPLINE tracks. It writes the model
  out and reads it back, then checks keyframes **and** intermediate
  times with its own matrix/quaternion/Hermite/skinning math: per-node
  world-matrix conjugacy, independently sampled bone points, triangle
  normals vs. rewound winding, sparse/interleaved/shared accessors,
  double-mirror restoration, source immutability/rewritability and all
  rejection cases. Run under `-fsanitize=address,undefined` it is clean.
* `verify_mirror.py` is a separate, dependency-free Python reference
  parser/checker over the emitted GLB files (182 checks); it reproduces
  the C checker's bone samples and conjugacy results independently.
* `tests/tester_v3_mirror.c` is the compact API-level regression suite
  (88 checks), built by both the Makefile and CMake targets.

Generated artifacts live in `task_support/output/` (git-ignored).
