#!/bin/sh
# Build and run the long-reference token API verification test.
# Mirrors task_support/baseline.sh toolchain flags so the portable C path is
# used on Darwin/arm64 just like the example build.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build="$root/build"
mkdir -p "$build"
cc -std=gnu11 -O2 -Wall -Wextra \
    $(if [ "$(uname -s):$(uname -m)" = Darwin:arm64 ]; then echo "-U__aarch64__ -U__ARM_NEON"; fi) \
    "$root/tests/long_ref_token_test.c" -o "$build/long_ref_token_test"
"$build/long_ref_token_test" "$build/token_test_stream.h264"

# Optional real-decoder cross-check of the stream dumped by the C test.
if command -v ffmpeg >/dev/null 2>&1; then
    echo "ffmpeg decode check:"
    ffmpeg -v error -i "$build/token_test_stream.h264" -f null -
    echo "  ffmpeg decoded token_test_stream.h264 without errors"
fi
