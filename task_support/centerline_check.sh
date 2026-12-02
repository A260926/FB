#!/bin/bash
# Builds the exact centerline library + self-checking demo and generates the
# SVG artifacts into artifacts/. Exits non-zero if any check fails.
set -euo pipefail
cd "$(dirname "$0")/.."

CXX="${CXX:-c++}"
BUILD_DIR="${BUILD_DIR:-build}"
OUT_DIR="${OUT_DIR:-artifacts}"
mkdir -p "$BUILD_DIR" "$OUT_DIR"

echo "== compiling centerline library and demo =="
$CXX -O2 -std=c++17 -Wall -Wextra -Wno-unused-parameter \
  -I src \
  tools/centerline_demo.cpp \
  src/centerline.cpp \
  src/centerline_svg.cpp \
  src/polypartition.cpp \
  -o "$BUILD_DIR/centerline_demo"

echo "== running centerline checks and writing SVG to $OUT_DIR =="
"$BUILD_DIR/centerline_demo" "$OUT_DIR"

echo "== also verifying the original PolyPartition baseline still builds =="
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
$CXX -O2 -std=c++17 -I src task_support/baseline.cpp src/polypartition.cpp -o "$out/check"
"$out/check"

echo "== artifacts =="
ls -la "$OUT_DIR"
