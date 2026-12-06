#!/bin/sh
set -eu

# Runs from the repository root.
#
# Builds the decoder and the deinterlace regression binaries, derives the
# TFF/mixed MPEG-2 fixtures from the checked-in BFF fixture, shows the
# progressive/interlaced parity behaviour through the example decoder and
# runs the C regression tests. Everything is self contained: no external
# decoder library and no media download are required.

repo=$(cd "$(dirname "$0")/.." && pwd)
cd "$repo"

# Prefer the platform temp dir; fall back to an in-repo directory if the
# environment forbids creating one there.
tmp="${TMPDIR:-/tmp}/mpeg2dec_deint.$$"
if ! mkdir -p "$tmp" 2>/dev/null; then
    tmp="$repo/task_support/.run_tmp.$$"
    mkdir -p "$tmp"
fi
trap 'rm -rf "$tmp"' EXIT

# Deterministically create tff.m2v and mixed.m2v next to bff.m2v/progressive.m2v.
python3 -I task_support/gen_fixtures.py

cmake -S . -B "$tmp/build" -DCMAKE_BUILD_TYPE=Release > "$tmp/cmake.log" 2>&1
cmake --build "$tmp/build" --target mpeg2dec deint_regress deint_unit \
      --parallel 4 >> "$tmp/cmake.log" 2>&1

# --- Encoded-stream smoke checks through the example decoder ---------------
# Sanity check for task_support/observe.c
cc -std=c99 -Wall -Wextra task_support/observe.c -o "$tmp/observe"

for fixture in progressive bff tff mixed; do
  for mode in 0 1; do
    "$tmp/build/mpeg2dec" -i "task_support/$fixture.m2v" -o "$tmp/$fixture-$mode.yuv" \
      -s 1 -n 8 --chroma_format YUV_420P --num_cores 1 --share_display_buf 0 \
      --deinterlace "$mode" > "$tmp/decode.log" 2>&1
  done
  "$tmp/observe" "$fixture" "$tmp/$fixture-0.yuv" "$tmp/$fixture-1.yuv"
done

# --- Deterministic C regression tests ---------------------------------------
# Direct deinterlacer checks (weave for both field orders, spatial fallback,
# image-edge handling and display-order history reset).
"$tmp/build/deint_unit"

# End-to-end checks through the real decoder API on I/P/B reordered streams:
# first-field byte preservation for TFF and BFF, progressive passthrough,
# rebuilt other-field interpolation, single- and multi-core parity, and the
# same rules on the drain/flush frames.
"$tmp/build/deint_regress" task_support
