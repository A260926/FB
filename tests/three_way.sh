#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradtest2"
mkdir -p "$out"

three_way() {
	n="$1"; lam="$2"; r="$3"; c="$4"; th="$5"
	tests/resize_pgm examples/phantom.pgm "$r" "$c" "$out/frame.pgm"
	tests/ref_srad  "$n" "$lam" "$r" "$c" "$out/frame.pgm" "$out/rd.pgm"
	tests/ref_float "$n" "$lam" "$r" "$c" "$out/frame.pgm" "$out/rf.pgm"
	./srad "$n" "$lam" "$r" "$c" "$th" "$out/frame.pgm" "$out/p.pgm" >/dev/null
	printf 'niter=%-3s %sx%s  double-vs-floatref: ' "$n" "$r" "$c"
	tests/cmp_pgm "$out/rd.pgm" "$out/rf.pgm"
	printf ' %-28s prod-vs-floatref:    ' ""
	tests/cmp_pgm "$out/rf.pgm" "$out/p.pgm"
}

three_way 1  0.25 240 256 4
three_way 8  0.25 240 256 4
three_way 30 0.3  1000 900 4
