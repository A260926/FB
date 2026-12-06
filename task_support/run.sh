#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/shared_document.cpp; fi
cmake -S support -B .task-build -DCMAKE_BUILD_TYPE=Debug
cmake --build .task-build -j 6
if [[ $mode == target ]]; then
  rm -f .task-build/target
c++ -std=c++14 -Iinclude -I. task_support/driver.c support/production-binding.cpp test/shared_document.cpp .task-build/libtv.a -pthread -o .task-build/target
  if [[ -n "${TMPDIR:-}" ]]; then
    output_log=$(mktemp "${TMPDIR%/}/target.XXXXXX" 2>/dev/null || mktemp)
  else
    output_log=$(mktemp)
  fi
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction lifetime; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
