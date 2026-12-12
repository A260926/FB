#!/bin/sh
set -eu
source_root="$(CDPATH= cd -- "$(dirname "$0")" && pwd)"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
c++ -O2 -std=c++17 "$source_root/pce_burgers.cpp" -o "$tmp/pce"
cd "$tmp"
for n in 24 48; do
    ./pce "$n" 0 384 .8 .15 0 wave > "summary-$n"
    python3 -B - "$n" <<'PY'
import math
import sys
n = int(sys.argv[1])
err = 0
with open("burgers.modes.txt") as f:
    next(f)
    for line in f:
        x, approx = map(float, line.split())
        exact = .25 - .5 * (.19 - .21 * math.tanh(.21 * (x - .19 * .8) / (.3)))
        err = max(err, abs(approx - exact))
print(f"wave grid {n}, maximum error {err:.12g}")
PY
done
