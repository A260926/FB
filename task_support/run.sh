#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
if [ "$mode" = target ] && [ ! -s tests/atlas_target.c ]; then echo 'Missing tests/atlas_target.c' >&2; exit 2; fi
build=$(mktemp -d "${TMPDIR:-/tmp}/task-build.XXXXXX")
trap 'rm -rf "$build"' EXIT
mkdir -p .task-output
cc=${CC:-cc}
"$cc" -std=c11 -O1 -Iinclude -Isource -Itask_support source/*.c task_support/baseline.c -lm -o "$build/baseline"
"$build/baseline" .task-output/baseline.ppm
if [ "$mode" = target ]; then
 test -s tests/atlas_target.c
 "$cc" -std=c11 -O1 -Iinclude -Isource -I. -Itask_support source/*.c task_support/harness.c tests/atlas_target.c -lm -o "$build/target"
 "$build/target"
fi
