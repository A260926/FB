#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-sonic.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CC:-cc}" -std=c99 -O2 task_support/baseline.c sonic.c -lm -o "$build/baseline"
"$build/baseline"
