#!/bin/sh
set -eu
mode=${1:-baseline}
case "$mode" in baseline) target=OFF;; target) test -f task_tests/deep_reduce.cpp; target=ON;; *) exit 2;; esac
build=$(mktemp -d "${TMPDIR:-/tmp}/openexr-deep.XXXXXX")
trap 'rm -rf "$build"' EXIT HUP INT TERM
cmake -S task_support -B "$build" -DCMAKE_BUILD_TYPE=Release -DTASK_TARGET="$target"
cmake --build "$build" --parallel 4 --target deep_baseline
"$build/deep_baseline" "$build"
if [ "$mode" = target ]; then
  cmake --build "$build" --parallel 4 --target deep_target
  if ! "$build/deep_target" "$build" > "$build/target.log" 2>&1; then
    cat "$build/target.log"
    exit 1
  fi
  cat "$build/target.log"
  for marker in DEPTH_REDUCTION_NORMAL_OK CONTINUOUS_BOUND_OK GLOBAL_MINIMUM_OK DEEP_STORAGE_OK; do
    grep -qx "$marker" "$build/target.log"
  done
fi
