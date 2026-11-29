#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/verify_stack.c; fi
make -s all
cc -std=c99 -Isrc/vm -Itask_support task_support/baseline.c task_support/host.c .task-build/libvm.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -Isrc/vm -Itask_support task_support/api_consumer.c task_support/host.c .task-build/libvm.a -lm -o .task-build/api_consumer
  .task-build/api_consumer
  test -s examples/verify_stack.c
  cc -std=c99 -Isrc/vm -Itask_support examples/verify_stack.c task_support/host.c .task-build/libvm.a -lm -o .task-build/example
  rm -f .task-build/proof.txt
  .task-build/example .task-build/proof.txt
  test -s .task-build/proof.txt
  test "$(cat .task-build/proof.txt)" = 'QVM_PROOF_OK peak=1 result=42'
  cc -std=c99 -I. -Isrc/vm checks/verify_stack.c task_support/driver.c task_support/host.c .task-build/libvm.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in flow summaries creation; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
