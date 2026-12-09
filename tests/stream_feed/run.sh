#!/bin/sh
# Builds the decoder library and streams the sample through the incremental
# decoder. Usage: tests/stream_feed/run.sh [file.webp] [piece_bytes]
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build="$root/build-stream-feed"
mkdir -p "$build"
cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release \
  -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
  -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF \
  -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF \
  -DWEBP_BUILD_LIBWEBPMUX=OFF >/dev/null
cmake --build "$build" --target webpdecoder -j4 >/dev/null
${CC:-cc} -O2 -I"$root/src" "$here/stream_feed.c" "$build/libwebpdecoder.a" \
  -lpthread -o "$build/stream_feed"
"$build/stream_feed" "${1:-$here/sample_lossless.webp}" "${2:-128}"
