#!/bin/sh
set -eu
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++17 -O2 -Isrc examples/wave_demo.cpp src/methods.cpp -o "$temp/wave_demo"
"$temp/wave_demo"
