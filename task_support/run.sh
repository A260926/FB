#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/collapse_cases.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  "${CXX:-c++}" -std=c++20 -O0 -I. tests/collapse_cases.cpp -x c++ task_support/driver.c -x none .task-build/libyoga.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
"${CXX:-c++}" -std=c++20 -O0 -I. task_support/baseline.cpp .task-build/libyoga.a -o .task-build/baseline
.task-build/baseline
