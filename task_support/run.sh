#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-rubberband.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
if [ "$(uname -s)" = Darwin ]; then
    set -- -framework Accelerate
else
    set --
fi
"${CXX:-c++}" -std=c++17 -O2 task_support/baseline.cpp single/RubberBandSingle.cpp "$@" -o "$build/baseline"
"$build/baseline"
