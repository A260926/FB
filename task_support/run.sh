#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_cases.c; fi
mkdir -p .task-build && cc -std=c99 -O2 -I. -c hydrogen.c -o .task-build/hydrogen.o
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -I. task_support/public_consumer.c .task-build/hydrogen.o -o .task-build/public_consumer && .task-build/public_consumer && cc -std=c99 -O2 -I. tests/task_cases.c task_support/driver.c .task-build/hydrogen.o -o .task-build/target && test -s examples/secretbox_iov.c && cc -std=c99 -O2 -I. examples/secretbox_iov.c .task-build/hydrogen.o -o .task-build/example && .task-build/example > .task-build-example.log && cat .task-build-example.log && grep -q SECRETBOX_IOV_DEMO_OK .task-build-example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -O2 -I. task_support/baseline.c .task-build/hydrogen.o -o .task-build/baseline && .task-build/baseline
