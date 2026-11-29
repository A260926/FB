#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/stack_guard.c; fi
make -s chibicc
mkdir -p .task-build
./chibicc -S -o .task-build/normal.s task_support/normal.c
cc -c .task-build/normal.s -o .task-build/normal.o
cc task_support/baseline.c .task-build/normal.o -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c11 -I. task_support/driver.c checks/stack_guard.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in access abi frames; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s runtime/stack_guard.c
  test -s runtime/stack_guard.h
  ./chibicc -fstack-object-check -S -o .task-build/instrument_probe.s task_support/instrument_probe.c
  cc -c .task-build/instrument_probe.s -o .task-build/instrument_probe.o
  cc -std=c11 -I. task_support/probe_host.c .task-build/instrument_probe.o runtime/stack_guard.c -o .task-build/api_probe
  .task-build/api_probe
fi
.task-build/baseline
