#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmpbase=${TMPDIR:-/tmp}
out=$(mktemp -d "$tmpbase/vx-distance-example.XXXXXX")
trap 'rm -rf "$out"' EXIT HUP INT TERM
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra -I"$root" \
    "$root/task_support/distance_example.c" -lm -o "$out/distance_example"
"$out/distance_example"
