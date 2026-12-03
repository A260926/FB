#!/bin/sh
# Build and run the fixed-length export self-check / pulse alignment demo,
# plus the original baseline regression.  Run from the repository root:
#   sh task_support/run_fixed_export.sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-sonic-fixed.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra task_support/baseline.c sonic.c -lm -o "$build/baseline"
"$build/baseline"
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra task_support/fixed_export_check.c sonic.c -lm -o "$build/fixed_export_check"
"$build/fixed_export_check"
