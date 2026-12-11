#!/bin/sh
# Build the serial binary and run the Sedov problem with a few region layouts.
set -e
cd "$(dirname "$0")"
make -s lulesh2.0 >/dev/null
for args in "-s 10 -r 1" "-s 10 -r 11" "-s 16 -r 1" "-s 16 -r 11"; do
  echo "== lulesh2.0 $args"
  ./lulesh2.0 $args | grep -E "Iteration count|Final Origin Energy|MaxRelDiff"
done
