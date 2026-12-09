#!/usr/bin/env bash
# Thread determinism and memory checks (test scaffolding).
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradmem"
mkdir -p "$out"

cc -O2 tests/memwrap.c -o tests/memwrap

echo "== byte-identical output across 1..4 threads =="
for spec in "8 0.25 3000 3000" "30 0.3 1000 900" "16 0.25 513 401"; do
	set -- $spec
	for th in 1 2 3 4; do
		./srad "$1" "$2" "$3" "$4" "$th" examples/phantom.pgm "$out/d_${th}.pgm" >/dev/null
	done
	if cmp -s "$out/d_1.pgm" "$out/d_2.pgm" && cmp -s "$out/d_1.pgm" "$out/d_3.pgm" && cmp -s "$out/d_1.pgm" "$out/d_4.pgm"; then
		echo "OK  $spec: 1/2/3/4 threads byte-identical"
	else
		echo "FAIL $spec: outputs differ"
	fi
done

echo "== peak RSS on the 3000x3000 stitched frame =="
tests/memwrap ./srad 8 0.25 3000 3000 4 examples/phantom.pgm "$out/big.pgm" >/dev/null
