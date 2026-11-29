#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/unwind_audit_cases.c; fi
mkdir -p .task-build
cmake -S . -B .task-build/upstream -DBDD_INCLUDE_TOOL=OFF -DBDD_INCLUDE_ISAGENERATOR_X86=OFF >.task-build/config.log 2>&1
cmake --build .task-build/upstream -j 2 >.task-build/build.log 2>&1
if [[ $mode == target ]]; then
  cc -std=c11 -I. -Iinc task_support/driver.c tests/unwind_audit_cases.c .task-build/upstream/libbddisasm.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in prolog chains epilog; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s examples/unwind_audit.c
  cc -std=c11 -Iinc examples/unwind_audit.c .task-build/upstream/libbddisasm.a -o .task-build/example
  .task-build/example
fi
cc -std=c11 -Iinc task_support/baseline.c .task-build/upstream/libbddisasm.a -o .task-build/baseline
.task-build/baseline
