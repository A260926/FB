#!/bin/sh
# Oscillating water in a parabolic bowl (Thacker's analytic solution) and a
# sea-at-rest check, at a few grid resolutions.
set -e
cd "$(dirname "$0")"
make -s build/SWE-Serial-Runner
for n in 50 100 200; do
  echo "== bowl ${n}x${n}"
  ./build/SWE-Serial-Runner -s bowl -x $n -y $n -c 4
done
echo "== seaatrest 100x100"
./build/SWE-Serial-Runner -s seaatrest -x 100 -y 100 -c 2 -e 0.5
