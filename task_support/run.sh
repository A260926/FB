#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/lsf_search_cases.c; fi
make clean all
cc -O2 -std=c99 -Iinclude -Isrc -Itask_support task_support/baseline.c .task-build/libbcg729.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -O2 -std=c99 -I. -Iinclude -Isrc tests/lsf_search_cases.c task_support/driver.c .task-build/libbcg729.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in optimality bounds history; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  bash task_support/check_api.sh
fi
.task-build/baseline
