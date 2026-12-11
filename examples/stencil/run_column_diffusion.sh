#!/usr/bin/env bash
# Builds and runs the column_diffusion example against the headers of this checkout.
# Needs a C++17 compiler with OpenMP (on macOS: Homebrew libomp).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="${TMPDIR:-/tmp}/gt_column_diffusion.$$"
CXX="${CXX:-c++}"
omp=(-fopenmp)
if [[ "$(uname)" == Darwin ]]; then
    prefix="$(brew --prefix libomp 2>/dev/null || echo /opt/homebrew/opt/libomp)"
    omp=(-Xpreprocessor -fopenmp -I"$prefix/include" -L"$prefix/lib" -lomp -Wl,-rpath,"$prefix/lib")
fi
"$CXX" -std=c++17 -O2 "${omp[@]}" -I"$root/include" "$here/column_diffusion.cpp" -o "$out"
"$out" "$@"
rm -f "$out"
