#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
rm -rf .task-build
if [[ $mode == target ]]; then
  test -s tests/liveness_cases.c
  test -s examples/liveness_checked.c
  bash task_support/build.sh ON
else
  bash task_support/build.sh OFF
fi
if [[ $mode == target ]]; then
  cc -std=c11 -Werror=implicit-function-declaration -I. -Iinclude -Isrc -Itask_support -I.task-build/funchook -Ivendor/capstone/include task_support/consumer.c examples/liveness_checked.c .task-build/funchook/libfunchook.a .task-build/funchook/_deps/capstone-build/libcapstone.a -o .task-build/consumer
  consumer_log=$(mktemp)
  .task-build/consumer >"$consumer_log" 2>&1 || { cat "$consumer_log"; rm -f "$consumer_log"; exit 7; }
  cat "$consumer_log"
  grep -qx 'CHECKED_CONSUMER_COMPLETE nop=4 reject_all_live=1 example=1' "$consumer_log"
  rm -f "$consumer_log"
  rm -f .task-build/target
cc -std=c11 -I. -Iinclude -Isrc -I.task-build/funchook -Ivendor/capstone/include task_support/driver.c tests/liveness_cases.c .task-build/funchook/libfunchook.a .task-build/funchook/_deps/capstone-build/libcapstone.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in flow scratch relocate; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c11 -Iinclude -Isrc -I.task-build/funchook task_support/baseline.c .task-build/funchook/libfunchook.a .task-build/funchook/_deps/capstone-build/libcapstone.a -o .task-build/baseline
.task-build/baseline
