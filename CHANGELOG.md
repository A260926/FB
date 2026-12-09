# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- The RDP entry points (`simplify_coords`, `simplify_coords_idx`) now run an
  iterative, marker-based RDP core directly over the input coordinate buffer.
  C-contiguous float64 NumPy arrays are read zero-copy; the previous
  per-point `RdpIndex` vector (24 bytes/point) and recursive result-vector
  merges are gone, cutting call-time extra memory for a 2 M-point track to
  roughly one byte per input point plus the output.
- Step/state-like channels (binary switches, gears, counters and axis-aligned
  raster contours) are detected from long runs of identical second coordinates
  and simplified via a run-endpoint skeleton before RDP. The skeleton engine
  uses a squared-distance hot loop, verifies the tolerance contract on the
  original points and falls back to the exact engine; retained counts stay
  within 1% (+2 points) of the historical RDP result.
- GPS tracks and continuous analog channels keep the exact historical RDP
  decisions: the same `geo` Euclidean point-to-segment distance, right-most
  farthest tie break and strict epsilon split are used, so retained indices
  and output coordinates are unchanged for all supported input layouts and
  tolerance edge cases.
- The Visvalingam–Whyatt entry points are unchanged.

## [2.0.0] - 2026-10-11

### Changed

- **Breaking:** coordinates must have shape `(N, 2)`, and anything else raises `ValueError`. Previously, an `(N, 3)` input was silently misread as a different set of `(x, y)` pairs, producing an incorrect result.
- **Breaking:** coordinates must be numbers. Numeric strings such as `"1.0"` are no longer converted, and raise `ValueError`.
- The extension is now built from the Rust [geo](https://crates.io/crates/geo) crate using [PyO3](https://pyo3.rs) and [maturin](https://www.maturin.rs), replacing the Cython wrapper around the prebuilt [rdp](https://github.com/urschrei/rdp) library. The wheel no longer bundles a separate shared library. Results are unchanged.
- The GIL is released while simplifying.
- Simplification is faster for most inputs, particularly small ones and lists of coordinates.

### Added

- The source distribution can now be built and installed on platforms without a prebuilt wheel, given a Rust toolchain.
- The extension module declares support for free-threaded CPython builds.

### Removed

- **Breaking:** the ctypes interface in `simplification.util`. Use `simplification.cutil` instead, which has the same functions, but returns NumPy arrays for NumPy array input rather than always returning lists.
- **Breaking:** support for Python 3.10.

### Fixed

- Fortran-ordered NumPy arrays are accepted by every function. Previously, only `simplify_coords` accepted them.
- The `simplify_coords_idx` and `simplify_coords_vw_idx` docstrings show the correct function and index results.

## [1.0.0] and earlier

See the [commit history](https://github.com/urschrei/simplification/commits/v1.0.0).

[2.0.0]: https://github.com/urschrei/simplification/compare/v1.0.0...v2.0.0
[1.0.0]: https://github.com/urschrei/simplification/releases/tag/v1.0.0
