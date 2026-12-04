#!/bin/sh
set -eu
tmp=$(mktemp -d "${TMPDIR:-/tmp}/mpeg2dec.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cmake -S . -B "$tmp/build" -DCMAKE_BUILD_TYPE=Release > "$tmp/build.log" 2>&1 ||
  { cat "$tmp/build.log" >&2; exit 1; }
cmake --build "$tmp/build" --target mpeg2dec --parallel 4 >> "$tmp/build.log" 2>&1 ||
  { cat "$tmp/build.log" >&2; exit 1; }
"${CC:-cc}" -std=c99 -Wall -Wextra task_support/observe.c -o "$tmp/observe"
for fixture in progressive bff; do
  for mode in 0 1; do
    "$tmp/build/mpeg2dec" -i "task_support/$fixture.m2v" -o "$tmp/$fixture-$mode.yuv" \
      -s 1 -n 8 --chroma_format YUV_420P --num_cores 1 --share_display_buf 0 \
      --deinterlace "$mode" > "$tmp/decode.log" 2>&1 ||
      { cat "$tmp/decode.log" >&2; exit 1; }
  done
  "$tmp/observe" "$fixture" "$tmp/$fixture-0.yuv" "$tmp/$fixture-1.yuv"
done
