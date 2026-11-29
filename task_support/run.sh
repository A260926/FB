#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/arrival_scheduler.c; fi
rm -rf .task-build
cmake -S task_support -B .task-build/cmake -DCMAKE_BUILD_TYPE=Release -DTASK_TARGET="$([[ $mode == target ]] && echo ON || echo OFF)"
cmake --build .task-build/cmake --target rist_production baseline -j 4
if [[ $mode == target ]]; then
  test -s examples/arrival_scheduler.c
cmake --build .task-build/cmake --target target arrival_example baseline --clean-first -j 4
cp .task-build/cmake/target .task-build/target
.task-build/cmake/arrival_example
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in selection accounting wire; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/cmake/baseline
