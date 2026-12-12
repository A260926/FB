#!/bin/sh
set -eu
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
rustc -O --edition 2021 --cfg 'feature="alloc"' --crate-name deunicode --crate-type rlib src/lib.rs -o "$out/libdeunicode.rlib"
rustc -O --edition 2021 catalog.rs --extern deunicode="$out/libdeunicode.rlib" -o "$out/catalog"
"$out/catalog"
