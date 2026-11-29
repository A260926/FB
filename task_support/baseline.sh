#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -O1 -pthread -Iinclude example/hull.cpp -o "$scratch/hull" && "$scratch/hull"
