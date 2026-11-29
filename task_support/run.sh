#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/noise_shape_cases.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -O1 -I . -I libtwolame task_support/driver.c tests/noise_shape_cases.c .task-build/libtwolame.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in recurrence joint stream; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s libtwolame/noise_shape.c
  cc -std=c99 -Werror=implicit-function-declaration -I libtwolame task_support/api_probe.c .task-build/libtwolame.a -lm -o .task-build/api_probe
  .task-build/api_probe
  bash task_support/check_example.sh
fi
.task-build/baseline
