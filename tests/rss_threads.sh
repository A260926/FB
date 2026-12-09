#!/usr/bin/env bash
# RSS across thread counts plus a coarse timing check (test scaffolding).
set -u
cd "$(dirname "$0")/.."
out="$TMPDIR/sradrss"
mkdir -p "$out"
cc -O2 tests/memwrap.c -o tests/memwrap

for th in 1 2 3 4; do
	printf 'threads=%s  ' "$th"
	tests/memwrap ./srad 8 0.25 3000 3000 "$th" examples/phantom.pgm "$out/big_$th.pgm" >/dev/null
done

echo "== timing (compute phase), 3000x3000, 8 iterations =="
for th in 1 2 4; do
	printf 'threads=%s: ' "$th"
	./srad 8 0.25 3000 3000 "$th" examples/phantom.pgm "$out/t_$th.pgm" | grep COMPUTE
done
