#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-ggwave.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -Iinclude task_support/parallel_rx.cpp src/ggwave.cpp -o "$build/parallel_rx"
"$build/parallel_rx"
