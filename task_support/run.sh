#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cmake -S . -B "$out/build" -DCMAKE_BUILD_TYPE=Release -DASTCENC_UNIVERSAL_BUILD=OFF -DASTCENC_ISA_NONE=ON -DASTCENC_ISA_NEON=OFF -DASTCENC_UNITTEST=OFF; cmake --build "$out/build" --parallel 3; printf '\000\000\002\000\000\000\000\000\000\000\000\000\004\000\004\000\030\040' >"$out/in.tga"; for i in 1 2 3 4 5 6 7 8; do printf '\200\177\377\321\231\331' >>"$out/in.tga"; done; "$out/build/Source/astcenc-none" -cl "$out/in.tga" "$out/image.astc" 4x4 -fastest -normal -j 1; "$out/build/Source/astcenc-none" -dl "$out/image.astc" "$out/out.tga" -j 1; test "$(wc -c <"$out/image.astc")" -eq 32 && test -s "$out/out.tga"; printf 'astc_header_and_block_bytes=32\n'
