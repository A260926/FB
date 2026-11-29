#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-reverb.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CC:-cc}" -std=c99 -O2 task_support/baseline.c src/reverb.c -lm -o "$build/baseline"
"$build/baseline"
