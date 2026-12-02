# Projection sampling demo

All coordinates are produced by `nestegg_projection_sample()` from a `nestegg_projection` descriptor built from track metadata (scenario 04 through `nestegg_track_projection` on a synthetic WebM, then the reader is destroyed).  The CPU sampler below samples the painted colored lat/lon storage grid; the shader path evaluates the same two-stage mapping from the descriptor fields with the formulas documented in `nestegg.h`.

Conventions: `u` grows left-to-right across the stored raster, `v` top-to-bottom (raster origin); the full-sphere seam is half-open (`back-seam` maps to u=0 and wraps); crop edges are closed and set `boundary=1`; exact poles use u=0.5 with v=0/1.

## 01_full360 — Complete 360 degree equirectangular coverage

raster 240x120; PixelCrop top=0 bottom=0 left=0 right=0 (visible rect 0,0 240x120); spherical crops top=0.0000 bottom=0.0000 left=0.0000 right=0.0000; pose yaw=0.0 pitch=0.0 roll=0.0; descriptor source: direct init.

| ray | direction (right,up,forward) | u | v | coverage | boundary | sampled RGB |
|---|---|---|---|---|---|---|
| front | (0.000, 0.000, 1.000) | 0.500000 | 0.500000 | covered | 0 | `rgb(68,240,242)` |
| right | (1.000, 0.000, 0.000) | 0.750000 | 0.500000 | covered | 0 | `rgb(157,68,242)` |
| left | (-1.000, 0.000, 0.000) | 0.250000 | 0.500000 | covered | 0 | `rgb(153,242,68)` |
| up-pole | (0.000, 1.000, 0.000) | 0.500000 | 0.000000 | covered | 1 | `rgb(49,174,175)` |
| down-pole | (0.000, -1.000, 0.000) | 0.500000 | 1.000000 | covered | 1 | `rgb(49,174,175)` |
| back-seam | (0.000, 0.000, -1.000) | 0.000000 | 0.500000 | covered | 0 | `rgb(242,70,68)` |
| lon+45 | (0.707, 0.000, 0.707) | 0.625000 | 0.500000 | covered | 0 | `rgb(68,109,242)` |
| lon-45 | (-0.707, 0.000, 0.707) | 0.375000 | 0.500000 | covered | 0 | `rgb(68,242,114)` |
| lat+45 | (0.000, 0.707, 0.707) | 0.500000 | 0.250000 | covered | 0 | `rgb(62,220,222)` |
| lat-45 | (0.000, -0.707, 0.707) | 0.500000 | 0.750000 | covered | 0 | `rgb(62,220,222)` |
| lat+60 | (0.000, 0.866, 0.500) | 0.500000 | 0.166667 | covered | 0 | `rgb(58,206,208)` |
| lon-120 | (-0.866, 0.000, -0.500) | 0.166667 | 0.500000 | covered | 0 | `rgb(242,240,68)` |

## 02_partial — Spherical crop only: 180deg x 90deg window

raster 240x120; PixelCrop top=0 bottom=0 left=0 right=0 (visible rect 0,0 240x120); spherical crops top=0.2500 bottom=0.2500 left=0.2500 right=0.2500; pose yaw=0.0 pitch=0.0 roll=0.0; descriptor source: direct init.

| ray | direction (right,up,forward) | u | v | coverage | boundary | sampled RGB |
|---|---|---|---|---|---|---|
| front | (0.000, 0.000, 1.000) | 0.500000 | 0.500000 | covered | 0 | `rgb(68,241,242)` |
| right | (1.000, 0.000, 0.000) | 1.000000 | 0.500000 | covered | 1 | `rgb(154,68,242)` |
| left | (-1.000, 0.000, 0.000) | 0.000000 | 0.500000 | covered | 1 | `rgb(154,242,68)` |
| up-pole | (0.000, 1.000, 0.000) | 0.500000 | -0.500000 | OUTSIDE | 0 | — |
| down-pole | (0.000, -1.000, 0.000) | 0.500000 | 1.500000 | OUTSIDE | 0 | — |
| back-seam | (0.000, 0.000, -1.000) | 1.500000 | 0.500000 | OUTSIDE | 0 | — |
| lon+45 | (0.707, 0.000, 0.707) | 0.750000 | 0.500000 | covered | 0 | `rgb(68,110,242)` |
| lon-45 | (-0.707, 0.000, 0.707) | 0.250000 | 0.500000 | covered | 0 | `rgb(68,242,113)` |
| lat+45 | (0.000, 0.707, 0.707) | 0.500000 | 0.000000 | covered | 1 | `rgb(62,222,223)` |
| lat-45 | (0.000, -0.707, 0.707) | 0.500000 | 1.000000 | covered | 1 | `rgb(62,222,223)` |
| lat+60 | (0.000, 0.866, 0.500) | 0.500000 | -0.166667 | OUTSIDE | 0 | — |
| lon-120 | (-0.866, 0.000, -0.500) | -0.166667 | 0.500000 | OUTSIDE | 0 | — |

## 03_pose3 — Yaw 33, pitch -12, roll 18 with full sphere

raster 320x192; PixelCrop top=0 bottom=0 left=0 right=0 (visible rect 0,0 320x192); spherical crops top=0.0000 bottom=0.0000 left=0.0000 right=0.0000; pose yaw=33.0 pitch=-12.0 roll=18.0; descriptor source: direct init.

| ray | direction (right,up,forward) | u | v | coverage | boundary | sampled RGB |
|---|---|---|---|---|---|---|
| front | (0.000, 0.000, 1.000) | 0.403110 | 0.500785 | covered | 0 | `rgb(68,242,139)` |
| right | (1.000, 0.000, 0.000) | 0.652955 | 0.380433 | covered | 0 | `rgb(67,82,238)` |
| left | (-1.000, 0.000, 0.000) | 0.152955 | 0.619567 | covered | 0 | `rgb(238,222,67)` |
| up-pole | (0.000, 1.000, 0.000) | 0.154105 | 0.119569 | covered | 0 | `rgb(199,189,56)` |
| down-pole | (0.000, -1.000, 0.000) | 0.654105 | 0.880431 | covered | 0 | `rgb(56,66,199)` |
| back-seam | (0.000, 0.000, -1.000) | 0.903110 | 0.499215 | covered | 0 | `rgb(242,68,171)` |
| lon+45 | (0.707, 0.000, 0.707) | 0.522292 | 0.417048 | covered | 0 | `rgb(67,216,240)` |
| lon-45 | (-0.707, 0.000, 0.707) | 0.283784 | 0.584103 | covered | 0 | `rgb(119,240,67)` |
| lat+45 | (0.000, 0.707, 0.707) | 0.347266 | 0.272223 | covered | 0 | `rgb(63,226,78)` |
| lat-45 | (0.000, -0.707, 0.707) | 0.459189 | 0.729252 | covered | 0 | `rgb(63,225,184)` |
| lat+60 | (0.000, 0.866, 0.500) | 0.313304 | 0.202483 | covered | 0 | `rgb(78,214,60)` |
| lon-120 | (-0.866, 0.000, -0.500) | 0.064596 | 0.602499 | covered | 0 | `rgb(239,133,67)` |

## 04_stacked — Spherical crop + PixelCrop + all three poses

raster 320x192; PixelCrop top=0 bottom=0 left=4 right=6 (visible rect 4,0 310x192); spherical crops top=0.1250 bottom=0.0625 left=0.2500 right=0.0625; pose yaw=33.0 pitch=-12.0 roll=18.0; descriptor source: track (reader released).

| ray | direction (right,up,forward) | u | v | coverage | boundary | sampled RGB |
|---|---|---|---|---|---|---|
| front | (0.000, 0.000, 1.000) | 0.228245 | 0.462505 | covered | 0 | `rgb(68,242,142)` |
| right | (1.000, 0.000, 0.000) | 0.580300 | 0.314380 | covered | 0 | `rgb(67,81,238)` |
| left | (-1.000, 0.000, 0.000) | -0.124246 | 0.608697 | OUTSIDE | 0 | — |
| up-pole | (0.000, 1.000, 0.000) | -0.122624 | -0.006684 | OUTSIDE | 0 | — |
| down-pole | (0.000, -1.000, 0.000) | 0.581921 | 0.929761 | covered | 0 | `rgb(56,66,199)` |
| back-seam | (0.000, 0.000, -1.000) | 0.932791 | 0.460572 | covered | 0 | `rgb(242,68,169)` |
| lon+45 | (0.707, 0.000, 0.707) | 0.396184 | 0.359443 | covered | 0 | `rgb(67,218,240)` |
| lon-45 | (-0.707, 0.000, 0.707) | 0.060104 | 0.565049 | covered | 0 | `rgb(118,240,67)` |
| lat+45 | (0.000, 0.707, 0.707) | 0.149557 | 0.181197 | covered | 0 | `rgb(63,225,76)` |
| lat-45 | (0.000, -0.707, 0.707) | 0.307267 | 0.743695 | covered | 0 | `rgb(63,226,186)` |
| lat+60 | (0.000, 0.866, 0.500) | 0.101702 | 0.095364 | covered | 0 | `rgb(79,215,60)` |
| lon-120 | (-0.866, 0.000, -0.500) | -0.248751 | 0.587691 | OUTSIDE | 0 | — |

