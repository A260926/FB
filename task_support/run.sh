#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/masked_cases.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c11 -O2 -I. task_support/api_probe.c .task-build/libtiny_masked.a -o .task-build/api_probe
  .task-build/api_probe
  cc -std=c11 -O2 -DAES_MASKED_TRACE -I. task_support/driver.c tests/masked_cases.c .task-build/libtiny_masked_trace.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in nonlinear schedule stream failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
.task-build/share_domain
.task-build/upstream_tests
if [[ $mode == target ]]; then bash task_support/demo_check.sh; fi
