#!/bin/sh
# Reproducible deinterlacer regression.
#
# Builds the decoder, derives the top-field-first and mixed clips from the
# checked-in bottom-field-first clip, and runs the C regression through the
# public decoder API (normal decode + flush drain, single-core and multi-core
# strip paths). No external decoder library and no downloaded media are used.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/mpeg2deint.XXXXXX")
trap 'rm -rf "$work"' EXIT

cmake -S "$root" -B "$work/build" -DCMAKE_BUILD_TYPE=Release > "$work/cmake.log" 2>&1 ||
  { cat "$work/cmake.log" >&2; exit 1; }
cmake --build "$work/build" --parallel 4 >> "$work/cmake.log" 2>&1 ||
  { cat "$work/cmake.log" >&2; exit 1; }

# Keep all four clips together in the work directory.
cp "$root/task_support/progressive.m2v" "$work/progressive.m2v"
cp "$root/task_support/bff.m2v" "$work/bff.m2v"

cc -std=c99 -Wall -Wextra "$root/task_support/gen_fixtures.c" \
  -o "$work/gen_fixtures"
"$work/gen_fixtures" "$work/bff.m2v" "$work/tff.m2v" "$work/mixed.m2v"

cc -std=c99 -Wall -Wextra \
  -I"$root/common" -I"$root/decoder" \
  "$root/task_support/deinterlace_regression.c" \
  "$work/build/libmpeg2dec.a" -lpthread -lm \
  -o "$work/deinterlace_regression"

"$work/deinterlace_regression" "$work"
