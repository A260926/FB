# SRAD test scaffolding

These files support local verification only; none of them is linked into the
shipped `srad` binary and they introduce no dependency beyond the system C
toolchain.

Reference and comparison helpers:

- `ref_srad.c`   — naive, obviously-correct **double**-precision SRAD over
  whole-image arrays (single thread). Used as the high-precision oracle.
- `ref_float.c`  — same structure but with float image storage, to attribute
  any residual difference to storage precision versus tiling.
- `cmp_pgm.c`    — pixel-level PGM diff; exit 0 when max |diff| <= 1 and the
  fraction differing by 1 is at most 0.1 % (the physicist's acceptance rule).
- `resize_pgm.c` — produces pre-resized frames with the tool's tile/crop
  wrapping rules so both binaries can consume identical inputs.
- `gen_pgm.c`    — deterministic synthetic frames (bright high-gain, dark
  low-contrast, multiplicative speckle).
- `memwrap.c`    — reports the child's peak RSS via `getrusage`.
- `sweep_levels.c` — demonstrates why output quantization must round to
  nearest rather than truncate.

Drivers:

- `run_compare.sh` — parameter sweep against the double reference.
- `three_way.sh`   — double ref vs float ref vs production.
- `stress.sh`      — bright/dark/speckle frames, 9 Mp panoramic frame and
  the 3000x3000 stitched frame.
- `mem_thread.sh`, `rss_threads.sh` — byte-identical output across 1..4
  threads and peak RSS measurements.
- `edge.sh`        — narrow frames (threads > columns), cropping, tile-width
  boundaries.
- `checks.sh`      — `-Wall -Wextra`, ASan/UBSan, P2/P5 parity, repeat-run
  determinism, zero-iteration identity.

The drivers compile the helper they need into this directory; run
`make clean`-style cleanup by removing the generated binaries here as well.
