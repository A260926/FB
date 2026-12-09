#!/usr/bin/env bash
# Build the coastline smoke run against include/ and serve a batch of tiles.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
if [ -n "${COAST_WORK:-}" ]; then
    work="$COAST_WORK"
else
    work="$(mktemp -d)"
    trap 'rm -rf "$work"' EXIT
fi
CXX="${CXX:-c++}"
"$CXX" -std=c++14 -O2 -DNDEBUG -I "$root/include" -I "$root/vendor/geometry.hpp/include" \
    -I "$root/vendor/variant/include" "$here/coast_tiles.cpp" -o "$work/coast_tiles"
python3 "$here/gen_coast.py" "$work/features.txt" "$work/requests.txt" "${COAST_SEED:-7}"
"$work/coast_tiles" "$work/features.txt" "$work/requests.txt" | tail -n 4
