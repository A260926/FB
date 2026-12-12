#!/bin/sh
set -eu
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sh build.sh "$out"
rustc -O --edition 2021 preview.rs --extern plotters_backend="$out/libplotters_backend.rlib" --extern plotters_svg="$out/libplotters_svg.rlib" -L "dependency=$out" -o "$out/preview"
"$out/preview"
