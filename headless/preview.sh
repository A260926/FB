#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 -B "$root/headless/build.py" "$root" "$root/headless/observe.cpp" "$work/observe"
echo "transport discrepancy / heap bytes per cell-step / solver CPU / final mass"
"$work/observe" 18 1 11 vary
"$work/observe" 54 0 36 bench
"$work/observe" 22 1 5 ee
"$work/observe" 16 2 20 exact
"$work/observe" 32 2 80 exact
