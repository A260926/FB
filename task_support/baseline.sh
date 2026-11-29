#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
rustc --edition=2018 --crate-name tegra_swizzle --crate-type rlib --cfg 'feature="std"' src/lib.rs -o "$scratch/libtegra_swizzle.rlib" && rustc --edition=2018 example/update.rs --extern tegra_swizzle="$scratch/libtegra_swizzle.rlib" -o "$scratch/update" && "$scratch/update"
