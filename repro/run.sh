#!/usr/bin/env bash
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
c++ -std=c++11 -O3 -DNDEBUG -I"$root/vendor" -I"$root/src" \
    "$root/repro/terrain.cpp" "$root/src/heightmap.cpp" "$root/src/blur.cpp" -o "$build/example"
"$build/example"
