#!/bin/bash
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
scratch="$(mktemp -d)"
trap 'rm -f "$scratch/preview"; rmdir "$scratch"' EXIT
c++ -std=c++17 -O3 -DNDEBUG -ffp-contract=off -I "$root" "$root/examples/pose-preview.cpp" -o "$scratch/preview"
"$scratch/preview" "$root/examples/preview-layouts.txt"
