#!/bin/sh
# Compare per-byte encode cost of tiny CRAM-style slices against large ones.
# Run from the top of the source tree after ./configure && make.
set -e
top=$(cd "$(dirname "$0")/.." && pwd)
cd "$top"
lib=htscodecs/.libs/libhtscodecs.a
[ -f "$lib" ] || { echo "build the library first (./configure && make)" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
${CC:-cc} -O2 -I. tests/slice_bench.c "$lib" -lbz2 -lm -lpthread -o "$work/slice_bench"
cat tests/names/*.names > "$work/all.names"
cut -f1 tests/dat/q40+dir | tr -d '\n' > "$work/qual"
for n in 20000 200 40; do
    echo "== $n names per slice, $(expr $n \* 100) quality bytes per slice"
    "$work/slice_bench" -n $n -q $(expr $n \* 100) "$work/all.names" "$work/qual"
done
