# Mesh2D explicit-contour verification evidence

Sample rate assumed for time conversion: 44100 Hz; arrival threshold (absolute): |v| >= 0.0001 (relative: 0.02 of peak).

## C++ vs independent cell-by-cell Python reference

All traces are the node velocity `v = 0.5*sum(in)` recorded after each scattering beat at the named grid point.

| scenario | max abs diff col1 | max abs diff col2 |
|---|---:|---:|
| L-shape | 2.116e-16 | 1.717e-16 |
| hole | 2.082e-16 | 2.220e-16 |
| rect-hole-points | 2.671e-16 | 2.082e-16 |
| barrier | 2.220e-16 | 0.000e+00 |
| parity-base | 2.220e-16 | 2.220e-16 |
| parity-same-K2 | 2.220e-16 | 2.220e-16 |
| parity-same-K3 | 2.220e-16 | 2.220e-16 |
| parity-chamfer-K2 | 1.934e-16 | 1.978e-16 |
| parity-chamfer-K3 | 1.934e-16 | 1.978e-16 |
| parity-barrier-K120 | 2.220e-16 | 1.804e-16 |

Full per-cell grid dump: 2904 cells, max |v_cpp-v_ref| = 9.714e-17; non-zero hole cells = 0.

## Arrival times and tails

### L-shape, pulse at (2,8), T=8192

| sample point | peak \|v\| | arrival (beat) abs | arrival (ms) | arrival (beat) rel-2% | arrival (ms) rel | tail RMS last 2048 | tail RMS/peak | -40dB settle (beat) | settle (ms) | tail energy frac last 4096 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| probe A near (2,9) | 5.0000e-01 | 2 | 0.045 | 2 | 0.045 | 4.9348e-05 | 0.0001 | 3264 | 74.0 | 0.0001 |
| probe B far around bend (9,2) | 1.8823e-01 | 14 | 0.317 | 14 | 0.317 | 4.9139e-05 | 0.0003 | 4032 | 91.4 | 0.0002 |

### Holed membrane (3x3 hole x,y 4..6), pulse at (1,5), T=8192

| sample point | peak \|v\| | arrival (beat) abs | arrival (ms) | arrival (beat) rel-2% | arrival (ms) rel | tail RMS last 2048 | tail RMS/peak | -40dB settle (beat) | settle (ms) | tail energy frac last 4096 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| probe A source side (2,5) | 5.0000e-01 | 2 | 0.045 | 2 | 0.045 | 6.3356e-05 | 0.0001 | 3136 | 71.1 | 0.0001 |
| probe B far side (9,5) | 2.6573e-01 | 13 | 0.295 | 13 | 0.295 | 6.8953e-05 | 0.0003 | 3520 | 79.8 | 0.0002 |

### Unedited full rectangle at the same points, T=8192

| sample point | peak \|v\| | arrival (beat) abs | arrival (ms) | arrival (beat) rel-2% | arrival (ms) rel | tail RMS last 2048 | tail RMS/peak | -40dB settle (beat) | settle (ms) | tail energy frac last 4096 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| probe (2,5) | 5.0000e-01 | 2 | 0.045 | 2 | 0.045 | 5.0354e-05 | 0.0001 | 3392 | 76.9 | 0.0001 |
| probe (9,5) | 3.4939e-01 | 9 | 0.204 | 11 | 0.249 | 6.0868e-05 | 0.0002 | 3584 | 81.3 | 0.0001 |

### Complete hole-column barrier, pulse at (2,5), T=4096

| sample point | peak \|v\| | arrival (beat) abs | arrival (ms) | arrival (beat) rel-2% | arrival (ms) rel | tail RMS last 2048 | tail RMS/peak | -40dB settle (beat) | settle (ms) | tail energy frac last 4096 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| left island (2,5) | 1.0000e+00 | 1 | 0.023 | 1 | 0.023 | 7.5097e-04 | 0.0008 | 2048 | 46.4 | 1.0000 |
| right island (8,5) | 0.0000e+00 | never | - | never | - | 0.0000e+00 | 0.0000 | >T | - | 0.0000 |

## Parity-round contour replacement

The `parity_same_k{2,3}` runs reinstall the identical rectangle after K=2 (even `counter_` phase, next beat is tick0-style) and K=3 (odd phase). Their traces are exactly equal to the never-edited `parity_base` (migration retains unchanged waveguides and boundary OnePole state). The `parity_chamfer_k{2,3}` and `parity_barrier_k120` runs change topology mid-run and match the Python reference's identity-migration update.

Split comparison against the same unedited rectangle baseline (probes (8,8) and (3,3); max abs velocity difference):

| run | K (replacement after K beats) | edit | pre-edit diff | post-edit diff @(8,8) | post-edit diff @(3,3) |
|---|---:|---|---:|---:|---:|
| parity_same_k2 | 2 | same contour re-install (even round) | 0e+00 | 0.000e+00 | 0.000e+00 |
| parity_same_k3 | 3 | same contour re-install (odd round) | 0e+00 | 0.000e+00 | 0.000e+00 |
| parity_chamfer_k2 | 2 | rect -> chamfer (even round) | 0e+00 | 2.930e-01 | 2.116e-01 |
| parity_chamfer_k3 | 3 | rect -> chamfer (odd round) | 0e+00 | 2.930e-01 | 2.116e-01 |
| parity_barrier_k120 | 120 | rect -> hole column (after energy) | 0e+00 | 1.779e-01 | 1.409e-01 |

## No-transmission-through-holes proof

A complete inactive column (x=5, all y) splits the 11x11 grid into two islands. After one pulse in the left island the right probe (8,5) stays exactly zero for 4096 beats in both the C++ build (max|v|=0.000e+00) and the cell reference (0.000e+00); the left probe peaks at 1.0000e+00. With the column active (control) the same pulse reaches (8,5). The 3x3-hole grid dump keeps every hole cell exactly zero.

## Result

All cross-checks and invariants passed. `task/out/api_smoke` additionally covers invalid-parameter atomicity, coefficient extremes, StkFrames and legacy API compatibility.

