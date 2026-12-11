#!/usr/bin/env bash
# Builds and runs examples/stationarity_screen.cc against the headers in include/.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="${BUILD_DIR:-$root/build-screen}"
mkdir -p "$out"
"${CXX:-c++}" -std=c++23 -O2 -Wno-deprecated-declarations -I"$root/include" \
    "$root/examples/stationarity_screen.cc" "$root/src/Utils/DateTime.cc" \
    -o "$out/stationarity_screen"
"$out/stationarity_screen"
