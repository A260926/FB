#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradone"
mkdir -p "$out"
tests/gen_pgm speckle 1 1 "$out/one.pgm"
cat "$out/one.pgm"
./srad 6 0.25 1 1 4 "$out/one.pgm" "$out/p.pgm" >/dev/null
tests/ref_srad 6 0.25 1 1 "$out/one.pgm" "$out/r.pgm"
echo "--- prod:"; cat "$out/p.pgm"
echo "--- ref:"; cat "$out/r.pgm"
