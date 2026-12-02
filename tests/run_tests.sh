#!/usr/bin/env bash
# Build and run the Mesh2D explicit-contour test suite in several
# configurations.  FP contraction is disabled so that the bit-exact
# comparisons between Mesh2D and the cell-by-cell reference mesh are
# flag-deterministic.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/mesh2d-contour-test.XXXXXXXX")
trap 'rm -rf "$out"' EXIT

srcs="tests/mesh2d_contour_test.cpp src/Mesh2D.cpp src/OnePole.cpp src/Stk.cpp"

for cfg in "-O0" "-O2" "-O0 -D_STK_DEBUG_"; do
  echo "=== configuration: -std=c++11 -ffp-contract=off -Wall -Wextra $cfg ==="
  c++ -std=c++11 -ffp-contract=off -Wall -Wextra $cfg -Iinclude \
    $srcs -o "$out/mesh2d_contour_test"
  "$out/mesh2d_contour_test"
done

printf '%s\n' MESH2D_CONTOUR_TESTS_OK
