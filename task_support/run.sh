#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/vp9_batch_output_test.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -I. -I.task-build task_support/driver.c test/vp9_batch_output_test.c .task-build/libvpx.a -lm -lpthread -o .task-build/target
  output_log=$(mktemp "${TMPDIR:-/tmp}/batch_target.XXXXXX" 2>/dev/null || mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in ReferenceOrder BufferLifetime Compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -I. -I.task-build task_support/baseline.c .task-build/libvpx.a -lm -lpthread -o .task-build/baseline
.task-build/baseline
