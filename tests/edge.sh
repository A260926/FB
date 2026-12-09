#!/usr/bin/env bash
# Edge cases: narrow frames (threads > columns), cropping, ROI boundary (test scaffolding).
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradedge"
mkdir -p "$out"
cc -O2 tests/ref_srad.c -lm -o tests/ref_srad
cc -O2 tests/cmp_pgm.c  -o tests/cmp_pgm
cc -O2 tests/gen_pgm.c -lm -o tests/gen_pgm
cc -O2 tests/resize_pgm.c -o tests/resize_pgm

echo "== narrow frames where requested threads exceed column count =="
for dims in "100 2" "50 3" "1 1" "3 4"; do
	set -- $dims
	tests/gen_pgm speckle "$1" "$2" "$out/n.pgm"
	for th in 1 4; do
		./srad 6 0.25 "$1" "$2" "$th" "$out/n.pgm" "$out/p_$th.pgm" >/dev/null
	done
	tests/ref_srad 6 0.25 "$1" "$2" "$out/n.pgm" "$out/r.pgm"
	printf '%sx%s th4-vs-ref: ' "$1" "$2"; tests/cmp_pgm "$out/r.pgm" "$out/p_4.pgm"
	cmp -s "$out/p_1.pgm" "$out/p_4.pgm" && echo "OK  1 vs 4 threads identical" || echo "FAIL thread mismatch"
done

echo "== cropped output (smaller than source) =="
tests/resize_pgm examples/phantom.pgm 120 100 "$out/crop_frame.pgm"
./srad 10 0.25 120 100 4 examples/phantom.pgm "$out/crop_p.pgm" >/dev/null
tests/ref_srad 10 0.25 120 100 "$out/crop_frame.pgm" "$out/crop_r.pgm"
tests/cmp_pgm "$out/crop_r.pgm" "$out/crop_p.pgm"

echo "== tile-width multiples and remainders =="
for cols in 31 32 33 63 64 65 96 97; do
	tests/gen_pgm speckle 70 "$cols" "$out/w.pgm"
	./srad 5 0.25 70 "$cols" 4 "$out/w.pgm" "$out/wp.pgm" >/dev/null
	tests/ref_srad 5 0.25 70 "$cols" "$out/w.pgm" "$out/wr.pgm"
	printf 'cols=%s  ' "$cols"; tests/cmp_pgm "$out/wr.pgm" "$out/wp.pgm"
done
