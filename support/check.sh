#!/bin/sh
set -eu
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
if [ "$mode" = target ]; then test -f tests/unicode_paragraph.cpp; fi
task_build=$(mktemp -d "${TMPDIR:-/tmp}/workbench-build.XXXXXX")
trap 'rm -rf "$task_build"' EXIT HUP INT TERM
cmake -S support -B "$task_build" -DCMAKE_BUILD_TYPE=Release
if [ "$mode" = baseline ]; then
  cmake --build "$task_build" --target paragraph_baseline --parallel 4
  "$task_build/paragraph_baseline"
else
  cmake --build "$task_build" --target paragraph_baseline paragraph_target --parallel 4
  "$task_build/paragraph_baseline"
  "$task_build/paragraph_target"
fi
