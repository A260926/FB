#!/bin/bash
set -euo pipefail
mkdir -p .task-build
sources=()
for s in src/*.cpp; do [[ $s == src/Main.cpp ]] || sources+=("$s"); done
${CXX:-c++} -std=c++17 -O1 -Isrc -I. "${sources[@]}" "$@"
