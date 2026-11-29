#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/rtm_cases.c; fi
bash task_support/build.sh "$mode"
if [[ $mode == target ]]; then
  test -s libudis86/rtm.c
test -s examples/rtm_audit.c
cc -std=c99 -I. task_support/driver.c tests/rtm_cases.c .task-build/libudis.a -o .task-build/target
cc -std=c99 -I. task_support/api_consumer.c .task-build/libudis.a -o .task-build/api-consumer
.task-build/api-consumer
cc -std=c99 -I. examples/rtm_audit.c .task-build/libudis.a -o .task-build/example
rm -f .task-build/demo.txt
.task-build/example task_support/demo.bin .task-build/demo.txt
cmp task_support/demo.expected .task-build/demo.txt
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in decode rollback visibility limits; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/base
.task-build/libcheck
echo LIBCHECK_COMPLETE
