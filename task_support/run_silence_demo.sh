#!/bin/sh
#
# Build and run task_support/silence_demo.cpp against the single-file
# Rubber Band amalgamation.  Mirrors task_support/run.sh.
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)

build=$(mktemp -d "${TMPDIR:-/tmp}/audio-rubberband-silence.XXXXXXXX")
trap 'rm -rf "$build"' EXIT

if [ "$(uname -s)" = Darwin ]; then
    set -- -framework Accelerate
else
    set --
fi

"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra \
    -I"$ROOT_DIR" \
    "$SCRIPT_DIR/silence_demo.cpp" \
    "$ROOT_DIR/single/RubberBandSingle.cpp" \
    "$@" -o "$build/silence_demo"

"$build/silence_demo"
