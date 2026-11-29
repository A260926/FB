#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -Iexample -Isrc example/decimate.cpp src/AudioOutputFilterDecimate.cpp src/AudioOutputFilterBiquad.cpp -o "$scratch/decimate" && "$scratch/decimate"
