#!/bin/bash
set -eu
cd "$(dirname "$0")"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
c++ -O2 -std=c++17 -I . resampler.cpp preview.cpp -o "$scratch/preview"
"$scratch/preview"
