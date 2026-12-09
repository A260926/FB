#!/usr/bin/env bash
# Stress scenarios named by the physicist (test scaffolding).
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradstress"
mkdir -p "$out"

cc -O2 tests/ref_srad.c   -lm -o tests/ref_srad
cc -O2 tests/cmp_pgm.c    -o tests/cmp_pgm
cc -O2 tests/gen_pgm.c -lm -o tests/gen_pgm

cmp_case() {
	src="$1"; n="$2"; lam="$3"; r="$4"; c="$5"; th="$6"
	./srad "$n" "$lam" "$r" "$c" "$th" "$src" "$out/p.pgm" >/dev/null
	tests/ref_srad "$n" "$lam" "$r" "$c" "$src" "$out/r.pgm"
	printf '%-22s n=%-3s %sx%s th=%s  ' "$(basename "$src")" "$n" "$r" "$c" "$th"
	tests/cmp_pgm "$out/r.pgm" "$out/p.pgm"
}

tests/gen_pgm bright   600 800  "$out/bright.pgm"
tests/gen_pgm dark     600 800  "$out/dark.pgm"
tests/gen_pgm speckle  600 800  "$out/speckle.pgm"

echo "== high-gain bright frame =="
cmp_case "$out/bright.pgm"  20 0.3 600 800 4
echo "== dark low-contrast frame, many iterations =="
cmp_case "$out/dark.pgm"    50 0.25 600 800 4
cmp_case "$out/dark.pgm"    80 0.25 600 800 3
echo "== multiplicative speckle =="
cmp_case "$out/speckle.pgm" 30 0.3 600 800 4

echo "== wide panoramic frame (~9 Mp), few iterations =="
tests/gen_pgm speckle 1500 6000 "$out/wide.pgm"
cmp_case "$out/wide.pgm" 5 0.25 1500 6000 4

echo "== 3000x3000 stitched frame =="
tests/gen_pgm speckle 3000 3000 "$out/big.pgm"
cmp_case "$out/big.pgm" 8 0.25 3000 3000 4
