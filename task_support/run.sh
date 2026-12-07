#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
if [[ $mode == target ]]; then rm -f .task-build/target .task-build/consumer .task-build/demo .task-build/consumer.log .task-build/demo.log; fi
if [[ $mode == target ]]; then test -s tests/capture_dispatch.cpp; fi
cmake -S task_support -B .task-build && cmake --build .task-build -j 4
if [[ $mode == target ]]; then
  c++ -std=c++20 -I. -pthread -Iinclude -Isrc task_support/driver.c tests/capture_dispatch.cpp .task-build/upstream/libftxui-component.a .task-build/upstream/libftxui-dom.a .task-build/upstream/libftxui-screen.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in routing topology reentrant; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline

if [[ $mode == target ]]; then bash task_support/finish-target.sh; fi
