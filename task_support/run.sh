#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/crystal_checks.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O2 -I. task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
test -s optics/bench.h
test -s optics/bench.cpp
shopt -s nullglob
extra_sources=(task_support/driver.c tests/crystal_checks.cpp)
extra_sources+=(optics/*.cpp)
c++ -std=c++17 -O2 -I. -x c++ "${extra_sources[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in interface transport detector; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
