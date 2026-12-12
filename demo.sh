#!/bin/bash
set -eu
cd "$(dirname "$0")"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
c++ -std=c++17 -O2 -DNANOFLANN_FIRST_MATCH -Iinclude demo.cpp -o "$tmp/demo"
"$tmp/demo"
