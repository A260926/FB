#!/usr/bin/env bash
# Test scaffolding: compares the production tool against the naive double
# reference over several parameter sets. Not part of the shipped binary.
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradtest"
mkdir -p "$out"

cc -O2 tests/ref_srad.c   -lm -o tests/ref_srad
cc -O2 tests/cmp_pgm.c    -o tests/cmp_pgm
cc -O2 tests/resize_pgm.c -o tests/resize_pgm

run_case() {
	n="$1"; lam="$2"; r="$3"; c="$4"; th="$5"
	# both binaries consume the same pre-resized frame, so the resize rules
	# themselves are not part of the numerical comparison
	tests/resize_pgm examples/phantom.pgm "$r" "$c" "$out/frame.pgm"
	./srad "$n" "$lam" "$r" "$c" "$th" "$out/frame.pgm" "$out/p.pgm" >/dev/null
	tests/ref_srad "$n" "$lam" "$r" "$c" "$out/frame.pgm" "$out/r.pgm"
	printf 'niter=%-3s lam=%-4s %sx%s th=%s  ' "$n" "$lam" "$r" "$c" "$th"
	tests/cmp_pgm "$out/r.pgm" "$out/p.pgm"
}

echo "== native phantom size, varied parameters =="
run_case 1   0.25 240 256 4
run_case 4   0.25 240 256 4
run_case 8   0.25 240 256 1
run_case 20  0.25 240 256 3
run_case 50  0.5  240 256 4
run_case 100 0.5  240 256 2

echo "== tiled/expanded sizes (exercise tile boundaries) =="
run_case 8   0.25 300 320  4
run_case 16  0.25 513 401  4
run_case 30  0.3  1000 900 4
