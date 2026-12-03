#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-reverb.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CC:-cc}" -std=c99 -O2 task_support/baseline.c src/reverb.c -lm -o "$build/baseline"
"$build/baseline"
"${CC:-cc}" -std=c99 -Wall -Wextra -O2 task_support/stems_test.c src/reverb.c -lm \
	-o "$build/stems_test"
"$build/stems_test"
