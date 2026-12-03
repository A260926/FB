#!/bin/sh
# Build and run the reverse-attribution demo for the two-prism groove, then
# independently verify the generated JSON/PLY/OBJ artifacts by their colors
# and coordinates.
#
# Usage: sh task_support/run_attribution_demo.sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(dirname "$SCRIPT_DIR")
BUILD="$ROOT/build"
OUT="$ROOT/attribution_output"

mkdir -p "$BUILD"
c++ -std=c++17 -O1 -pthread -I"$ROOT/include" \
    "$ROOT/example/attribution_demo.cpp" \
    -o "$BUILD/attribution_demo"

"$BUILD/attribution_demo" "$OUT"

python3 "$SCRIPT_DIR/verify_demo.py" "$OUT"
