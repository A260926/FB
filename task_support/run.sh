#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s src/tests/volume_sppm.cpp; fi
bash task_support/install.sh "$([[ $mode == target ]] && echo ON || echo OFF)"
if [[ $mode == target ]]; then
  cmake --build .task-build --target task_target -j 4
  cp .task-build/task_target .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in freeflight gather progressive render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
bash task_support/baseline.sh
if [[ $mode == target ]]; then
  .task-build/pbrt --nthreads 1 scenes/volume-sppm.pbrt
  test -s .task-build/volume-sppm.pfm
fi
