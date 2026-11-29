#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/photon_budget.cpp; fi
mkdir -p .task-build
cxx=${CXX:-c++}
common=(-std=c++17 -O1 -DNO_OMP -I. -Isrc)
if [[ $mode == target ]]; then
  test -s src/photon_budget.hxx
test -s src/photon_budget.cxx
"$cxx" "${common[@]}" -include src/photon_budget.hxx -c src/photon_budget.cxx -o .task-build/photon_budget.o
"$cxx" "${common[@]}" -include src/photon_budget.hxx task_support/api_consumer.cpp .task-build/photon_budget.o -o .task-build/api_consumer
.task-build/api_consumer
"$cxx" "${common[@]}" -include src/photon_budget.hxx task_support/driver.c tests/photon_budget.cpp .task-build/photon_budget.o -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in reservoir replay render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  "$cxx" "${common[@]}" task_support/baseline.cpp .task-build/photon_budget.o -o .task-build/baseline
else
  "$cxx" "${common[@]}" task_support/baseline.cpp -o .task-build/baseline
fi
.task-build/baseline
