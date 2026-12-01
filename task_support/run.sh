#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/aac960_contract.c; fi
rm -rf .task-build
bash checks/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -Isrc -Isrc/libhelix-aac -I. task_support/driver.c tests/aac960*.c .task-build/libaac.a -lm -o .task-build/target
cc -std=c99 -Werror=implicit-function-declaration -Isrc -Isrc/libhelix-aac checks/api_consumer.c .task-build/libaac.a -lm -o .task-build/api-consumer
.task-build/api-consumer
test -s examples/aac960.c
rm -f .task-build/example.pcm
cc -std=c99 -O2 -Isrc -Isrc/libhelix-aac examples/aac960.c .task-build/libaac.a -lm -o .task-build/example
.task-build/example .task-build/example.pcm
cc -std=c99 checks/output_check.c -o .task-build/output-check
.task-build/output-check .task-build/example.pcm
  output_log=$(mktemp 2>/dev/null || echo ".task-build/target-output.log")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in geometry spectrum continuity; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
