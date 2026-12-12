#!/usr/bin/env bash
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
c++ -std=c++17 -O2 -I"$root/include" "$root/repro/seam.cpp" -o "$scratch/seam"
"$scratch/seam"
