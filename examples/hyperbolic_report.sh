#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
c++ -std=c++11 -O2 -I "$root/include" "$root/examples/hyperbolic_report.cpp" -o "$work/report"
"$work/report"
