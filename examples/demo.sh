#!/usr/bin/env bash
# Builds the tool and runs it on the bundled phantom:
#  1) zero iterations at native size, compared pixel by pixel with the input
#  2) a 3000x3000 expanded frame (8 iterations), with peak memory reported
set -e
cd "$(dirname "$0")/.."
make -s
out="$(mktemp -d)"
./srad 0 0.5 240 256 2 examples/phantom.pgm "$out/zero.pgm" > /dev/null
paste <(grep -v '^#' examples/phantom.pgm | tail -n +4 | tr -s ' \n' '\n' | grep .) \
      <(tail -n +4 "$out/zero.pgm" | tr -s ' \n' '\n' | grep .) |
  awk '{n++; if ($1 != $2) d++} END {printf "zero-iteration pass: %d of %d pixels changed\n", d, n}'
if [ "$(uname -s)" = Darwin ]; then
  /usr/bin/time -l ./srad 8 0.25 3000 3000 2 examples/phantom.pgm "$out/big.pgm" 2> "$out/time.txt"
  grep -E 'maximum resident set size' "$out/time.txt"
else
  /usr/bin/time -v ./srad 8 0.25 3000 3000 2 examples/phantom.pgm "$out/big.pgm" 2> "$out/time.txt"
  grep -E 'Maximum resident set size' "$out/time.txt"
fi
echo "outputs in $out"
