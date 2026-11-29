#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -Igme example/bus.cpp gme/Multi_Buffer.cpp gme/Blip_Buffer.cpp -o "$scratch/bus" && "$scratch/bus"
