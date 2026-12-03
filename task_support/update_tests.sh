#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-update-tests.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
rustc --edition=2018 --crate-name tegra_swizzle --crate-type rlib --cfg 'feature="std"' src/lib.rs -o "$scratch/libtegra_swizzle.rlib" && rustc --edition=2018 --test tests/update.rs --extern tegra_swizzle="$scratch/libtegra_swizzle.rlib" -o "$scratch/update_tests" && "$scratch/update_tests"
