#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/entry_selection_cases.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  test -s libudis86/entry_select.h
  test -s examples/entry_select.c
  cc -std=c99 -O2 -I. task_support/consumer.c .task-build/libudis86.a -o .task-build/api-consumer
  .task-build/api-consumer
  cc -std=c99 -O2 -I. examples/entry_select.c .task-build/libudis86.a -o .task-build/example
  example_log=.task-build/example.log
  rm -f "$example_log"
  .task-build/example >"$example_log" 2>&1
  cat "$example_log"
  grep -qx 'ENTRY_EXAMPLE_OK' "$example_log"
  cc -std=c99 -O2 -I. tests/entry_selection_cases.c task_support/driver.c .task-build/libudis86.a -o .task-build/target
  output_log=$(mktemp "${TMPDIR:-/tmp}/entry-target.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in closure choice witness; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/libcheck
.task-build/baseline
