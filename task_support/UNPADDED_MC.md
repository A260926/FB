# Unpadded external-reference motion compensation

## Problem

The shared Daala motion-compensation kernel (`src/mc.c`) historically
assumed every reference plane carried the replicated edge ring produced by
`od_img_edge_ext()` inside the `OD_BUFFER_PADDING` allocation. A caller
experimenting with an external reference surface can only provide the
visible rectangle together with its own row stride (which may include
inter-row padding); it cannot add the extra border ring the library's
kernels read through.

This adds a geometry-aware path that threads the **actual readable
rectangle and the visible-plane byte strides** into prediction, and
reconstructs edge samples by coordinate clamping — exactly the same
edge replication the padded references get.

## API (internal, `src/mc.h`)

- `od_mc_plane` — `{data, xstride, ystride, width, height, high_depth,
  edge_padded}` describes one readable plane. `data` is pixel (0,0) of the
  visible rectangle; `ystride` may contain arbitrary row padding;
  `high_depth` selects the two-bytes-per-pixel FPR arithmetic;
  `edge_padded` marks the legacy ring layout.
- `od_mc_plane_contains()` — one whole-prediction footprint test for the
  exact taps of the 1/8-pel kernel (including the horizontal/vertical
  aprons, negative-MV floor shift and fractional-phase tap support).
- `od_mc_predict1fmv_plane8_c()` / `_plane16_c()` — bounded kernels with
  clamped edge fetches; the filter order, coefficients, scaling and
  rounding constants are line-for-line equivalent to
  `od_mc_predict1fmv8_c()` / `od_mc_predict1fmv16_c()`.
- `od_mc_predict_planes()` — geometry-aware counterpart of
  `od_mc_predict()`: four per-vertex plane descriptors (so reference
  selection still works per OBMC vertex), the same per-vertex prediction
  and the unchanged `od_mc_blend()` multi-surface composition.
- `od_mc_plane_init()` — build a descriptor from a `daala_image` plane.

Dispatch policy in `od_mc_predict_planes()`:

1. `edge_padded != 0` (all internal reference frames) → the original
   kernel/vtbl is used directly, with no bounds checks at all.
2. A bare plane whose complete kernel footprint is inside the rectangle
   → the original kernel is used unchanged (same kernel selection).
3. Only an edge-touching bare plane → the clamped bounded kernel.

The shared encoder/decoder block entry
`od_state_pred_block_from_setup()` (`src/state.c`) gains an optional
`od_state.mc_ext_plane[OD_FRAME_*][pli]` hook. When all hooks are NULL
(the default), the legacy `od_mc_predict()` call is unchanged. When a
hook is set for a reference role, vertices using that role take the
geometry path; other roles keep using their internal edge-extended
plane. This keeps reference selection, OBMC/split blending and
encode/decode shared results compatible.

## Validation

All checks are standalone C99 programs built with the same minimal
one-command style as `task_support/baseline.c` (no autotools needed).

- `sh task_support/run.sh` — original baseline plus the main MC
  equivalence suite (`task_support/test_unpadded_mc.c`).
- `sh task_support/run_unpadded_mc.sh` — the same suite with
  `-Wall -Wextra -Werror` and an AddressSanitizer +
  UndefinedBehaviorSanitizer build/run.
- `sh task_support/run_state_hook.sh` — links every platform-independent
  core source and drives the real `od_state_pred_block_from_setup()`
  hook against the library's own `od_img_edge_ext()` padded reference.
- `sh task_support/compile_core.sh` — compile-checks all top-level
  `src/*.c` translation units.

`test_unpadded_mc.c` compares the bounded bare-plane prediction against an
**independently constructed** padded reference (its own clamp-fill ring,
not `od_img_edge_ext`) running the untouched shared kernel, and compares
the *final blended prediction surface* byte-for-byte. Coverage includes:

- unequal width/height rectangles with explicit inter-row padding
  sentinel fills (e.g. 37×29 stride 44, 23×17 stride 28, 41×31,
  72×56 stride 85) and randomized geometries;
- fractional 1/8-pel vectors at **all four corners**, including negative
  vectors (`-9`, `-13`, …) that exercise arithmetic right shift and the
  two-axis horizontal-then-vertical rounding;
- an exhaustive 8×8 phase-pair matrix (phases 0..7 on both axes) at a
  top-left and bottom-right corner for both the 8-bit and 16-bit kernels;
- an out-of-phase subsampled chroma plane (odd 23×17 dimensions, 4×4
  corner blocks, a rectangular 8×16 block, and MVs derived through
  `OD_DIV_POW2_RE()`);
- a 32×32 block far from every edge whose footprint is verified inside
  the rectangle; a vtbl call counter proves it uses the original kernel
  while corner blocks use the bounded kernel and `edge_padded` planes
  always use the legacy kernel;
- the two-bytes-per-pixel FPR path with centered 12-bit samples and
  `OD_CLAMPFPR` rounding;
- four distinct per-vertex reference planes and every `oc`/`s` split
  blend configuration;
- randomized matrices (fixed seed) crossing dimensions, strides, block
  sizes, phases and MV ranges.
