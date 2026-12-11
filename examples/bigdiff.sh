#!/bin/sh
# Builds examples/bigdiff and compares a few generated config-like file pairs.
set -e
cd "$(dirname "$0")"
CXX="${CXX:-c++}"
OUT="${TMPDIR:-/tmp}/dtl-bigdiff.$$"
mkdir -p "$OUT"
trap 'rm -rf "$OUT"' EXIT
$CXX -O2 -Wall -I.. bigdiff.cpp -o "$OUT/bigdiff"
for spec in "2000 0.05 1" "20000 0.01 2" "30000 0.15 3" "50000 0.08 4" "60000 0.2 5"; do
    set -- $spec
    "$OUT/bigdiff" --gen "$1" "$2" "$3" "$OUT/old.txt" "$OUT/new.txt"
    echo "== $1 lines, about $2 of them edited"
    "$OUT/bigdiff" "$OUT/old.txt" "$OUT/new.txt"
done
