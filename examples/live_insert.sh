#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++11 -O2 -I. examples/live_insert.cpp -o "$work/live_insert"
"$work/live_insert"
