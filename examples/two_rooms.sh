#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"${CC:-cc}" -std=gnu11 -O2 -ffp-contract=off -Isrc src/reverb.c examples/two_rooms.c -lm -o "$work/two_rooms"
"$work/two_rooms"
