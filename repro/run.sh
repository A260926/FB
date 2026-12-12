#!/usr/bin/env bash
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
cc -std=c11 -O3 -DNDEBUG -I"$root" "$root/repro/lane.c" "$root/rtree.c" -lm -o "$build/lane"
"$build/lane"
