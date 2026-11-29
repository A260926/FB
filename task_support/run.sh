#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/ivtc_cases.c; fi
make clean all
cc -O2 -std=c99 -Iinclude task_support/baseline.c .task-build/libmpeg2.a -o .task-build/baseline
cc -O2 -std=c99 -Iinclude task_support/witness_decode.c .task-build/libmpeg2.a -o .task-build/witness_decode
if [[ $mode == target ]]; then
  cc -O2 -std=c99 -I. -Iinclude tests/ivtc_cases.c task_support/driver.c .task-build/libmpeg2.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in matching cadence replay; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  bash task_support/check_api.sh
fi
.task-build/baseline
.task-build/witness_decode
