#!/bin/sh
set -eu
repo="$1"
work="$2"
feed="$3"
"${CC:-cc}" -std=c99 -O2 -Dmalloc=gif_probe_malloc -Dcalloc=gif_probe_calloc \
    -Drealloc=gif_probe_realloc -c "$repo/gifenc.c" -o "$work/gifenc.o"
"${CC:-cc}" -std=c99 -O2 -I"$repo" "$feed" "$work/gifenc.o" -o "$work/feed"
