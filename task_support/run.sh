#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/stems.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O2 -I. -Ivendor/linear task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++17 -O2 -I. -Ivendor/linear -x c++ tests/stems.cpp task_support/driver.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in additive cancellation lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
if [[ $mode == target ]]; then
  test -s signalsmith-stems.h
  c++ -std=c++17 -O2 -I. -Ivendor/linear task_support/api.cpp -o .task-build/api
  .task-build/api
  test -s examples/stems.cpp
  c++ -std=c++17 -O2 -I. -Ivendor/linear examples/stems.cpp -o .task-build/example
  c++ -std=c++17 -O2 task_support/check_files.cpp -o .task-build/check-files
  mkdir -p .task-build/stems-output
  rm -f .task-build/stems-output/stem0.f64 .task-build/stems-output/stem1.f64 .task-build/stems-output/stem2.f64 .task-build/stems-output/mix.f64
  .task-build/example .task-build/stems-output
  .task-build/check-files .task-build/stems-output
fi
