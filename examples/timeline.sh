#!/bin/bash
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
temp="$(mktemp -d)"
trap 'rm -f "$temp/editor"; rmdir "$temp"' EXIT
cc -std=c11 -O3 -D_POSIX_C_SOURCE=200809L -I "$root/src" "$root/examples/timeline.c" "$root/src/track.c" "$root/src/dynarr.c" -lm -o "$temp/editor"
"$temp/editor" "$root/examples/curves.txt"
