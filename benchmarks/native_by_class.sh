#!/usr/bin/env bash
# Per-class throughput of the bundled uchardet C API (no Python involved).
# Builds the native benchmark once, then reports median time and ns/byte for
# whole-buffer input and for small incremental chunks, grouped by encoding.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="${BUILD_DIR:-$root/build-native}"
iterations="${ITERATIONS:-20}"
chunk="${CHUNK:-16}"

if [ ! -x "$build/benchmark/uchardet-benchmark" ]; then
  cmake -S "$root/src/ext/uchardet" -B "$build" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DBUILD_BINARY=OFF -DBUILD_BENCHMARK=ON >/dev/null
  cmake --build "$build" --parallel 2 >/dev/null
fi
bench="$build/benchmark/uchardet-benchmark"
t="$root/src/ext/uchardet/test"

run_class() {
  local name="$1"; shift
  local files=("$@")
  local whole small bytes
  whole="$("$bench" fresh "$iterations" 0 "${files[@]}" | sed -n 2p)"
  small="$("$bench" fresh "$iterations" "$chunk" "${files[@]}" | sed -n 2p)"
  bytes="$(echo "$whole" | cut -d, -f3)"
  awk -v n="$name" -v b="$bytes" -v w="$(echo "$whole" | cut -d, -f6)" \
      -v s="$(echo "$small" | cut -d, -f6)" -v c="$chunk" \
      'BEGIN { printf "%-14s %8d bytes  whole %8.3f ms (%6.1f ns/B)  chunk=%s %8.3f ms (%6.1f ns/B)\n", n, b, w, w*1e6/b, c, s, s*1e6/b }'
}

shopt -s nullglob
run_class "ascii"        "$t"/en/ascii.txt
run_class "utf-8"        "$t"/*/utf-8.txt
run_class "single-byte"  "$t"/*/iso-8859-* "$t"/*/windows-125* "$t"/*/ibm8* "$t"/*/mac-*
run_class "cjk-legacy"   "$t"/ja/euc-jp.txt "$t"/ja/shift_jis.txt "$t"/zh/gb18030.txt "$t"/zh/big5.txt "$t"/ko/johab.txt
