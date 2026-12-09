#!/bin/bash
# Builds the static library plus dictionaries and runs the line-by-line
# conversion benchmark.  Usage: bench/run.sh [config] [input.txt]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build/bench}"
CONFIG="${1:-s2twp}"
INPUT="${2:-$ROOT/test/benchmark/zuozhuan.txt}"
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF >/dev/null
cmake --build "$BUILD" -j "${JOBS:-4}" >/dev/null
"${CXX:-c++}" -std=c++17 -O2 -I"$ROOT/src" -I"$BUILD/src" \
  -I"$ROOT/deps/rapidjson-1.1.0" "$ROOT/bench/convert_bench.cpp" \
  "$BUILD/src/libopencc.a" "$BUILD/deps/marisa-0.3.1/libmarisa.a" \
  -o "$BUILD/convert_bench"
"$BUILD/convert_bench" "$ROOT/data/config/$CONFIG.json" "$BUILD/data" "$INPUT" "$BUILD/$CONFIG.out.txt"
