#!/bin/bash
set -eu
cd "$(dirname "$0")"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
c++ -O2 -std=c++17 main.cpp -o "$scratch/wave"
cp runfile.txt "$scratch/"
cd "$scratch"
printf 'n\n' | ./wave
awk -F, 'NR==11 {print "probe=" $5}' wave-sim.txt
