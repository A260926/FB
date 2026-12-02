[![Build Status](https://github.com/mozilla/nestegg/actions/workflows/build.yml/badge.svg)](https://github.com/mozilla/nestegg/actions/workflows/build.yml)

See INSTALL for build instructions.

Licensed under an ISC-style license.  See LICENSE for details.

## Equirectangular ProjectionPrivate sampling

This tree adds a C sampling-coordinate interface for mono
equirectangular (RFC 9559 `Projection` type 1) tracks that carry the
version 0 equi `ProjectionPrivate` crop payload (four zero version/flag
bytes followed by big-endian unsigned 0.32 top/bottom/left/right crop
ratios), plus the container `PixelCrop` rectangle.

- `nestegg_track_projection()` builds an independent value-only
  `nestegg_projection` descriptor from a track (safe to keep after
  `nestegg_destroy()` or seeks).
- `nestegg_projection_init()` builds the same descriptor from explicit
  metadata and raw `ProjectionPrivate` bytes.
- `nestegg_projection_sample()` / `nestegg_projection_sample_direction()`
  map a finite non-zero world direction `(right, up, forward)` through the
  yaw/pitch/roll pose chain and the two-stage spherical-crop -> PixelCrop
  mapping, returning normalized stored-texture `(u, v)` plus a coverage
  state and boundary flag.  Distinguishable status codes cover unsupported
  layouts, missing/malformed private data and illegal crops.

The CPU path calls the C function directly; the shader path consumes the
same descriptor fields with the formulas documented in
`include/nestegg/nestegg.h` and `task_support/PROJECTION_API.md` (which
also defines the seam, pole and half-open boundary conventions).

Verification and the colored lat/lon grid demo (full 360, partial field
of view, all three pose angles, stacked spherical + PixelCrop):

```sh
bash task_support/baseline.sh            # N3028_BASELINE_OK
bash task_support/run_projection_checks.sh   # 148 assertions + demo + cross-check
bash task_support/run_regress_matrix.sh  # upstream test/regress.test matrix
```

Rendered evidence is checked into `task_support/demo_output/`
(`contact_sheet.png`, per-scenario grids and ray-trace views,
`demo_report.md`, `rays.tsv`).
