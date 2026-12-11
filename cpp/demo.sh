#!/usr/bin/env bash
# Times fc_batch on 2-D point sets of growing size, single vs. Ward linkage.
set -euo pipefail
cd "$(dirname "$0")"
make -s all
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
for n in 5000 10000 20000; do
  ./fc_gen "$n" 2 42 tile > "$work/pts.csv"
  for m in single ward; do
    ./fc_batch "$m" "$work/pts.csv" "$work/out-$m.txt" 2>&1 | sed "s/^/n=$n  /"
  done
done
