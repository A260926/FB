#!/bin/sh
set -eu
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
c++ -std=c++17 -O0 -DEIGEN_MPL2_ONLY -DEIGEN_DONT_VECTORIZE -I include -I vendor/eigen examples/ring_preview.cpp -o "$dir/preview"
"$dir/preview"
