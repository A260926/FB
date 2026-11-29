#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/phase_sync.cpp; fi
bash task_support/build.sh "$mode"
if [[ $mode == target ]]; then
  cp .task-build/task_cases .task-build/target
.task-build/api_probe
.task-build/phase_example > .task-build/example.log
cat .task-build/example.log
grep -Fxq PHASE_SYNC_DEMO_OK .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in clock mapping pipeline lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/motion_baseline
