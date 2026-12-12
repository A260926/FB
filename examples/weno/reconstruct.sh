#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
c++ -std=c++11 -O2 -DNDEBUG -I"$base/include" -I"$base/src" \
    "$base/examples/weno/report.cpp" "$base/src/solvers/weno/weno.cpp" \
    "$base/src/solvers/weno/weno_matrices.cpp" "$base/src/poly/basis.cpp" \
    "$base/src/scipy/math/legendre.cpp" "$base/src/scipy/math/polynomials.cpp" \
    -o "$work/report"
"$work/report"
