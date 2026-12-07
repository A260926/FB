#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
case "${1:-baseline}" in
 baseline) casefile=support/baseline.cpp;;
 target) casefile=tests/grid_cases.cpp; if [ ! -f "$casefile" ]; then echo 'Add tests/grid_cases.cpp to demonstrate the new grid behavior' >&2; exit 2; fi;;
 *) echo 'usage: sh support/run.sh baseline|target' >&2; exit 2;;
esac
mkdir -p .runtime
"${CXX:-c++}" -std=c++20 -O0 -I. yoga/*.cpp yoga/*/*.cpp "$casefile" -o .runtime/grid-demo
.runtime/grid-demo
