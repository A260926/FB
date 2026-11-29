#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/loop_stretch.cpp; fi
mkdir -p .task-build
flags="-std=c++17 -O2 -I. -Ivendor/linear/include"
objs=""
if [[ $mode == target ]]; then
  test -s signalsmith-loop.cpp
  c++ $flags -c signalsmith-loop.cpp -o .task-build/signalsmith-loop.o
  objs=".task-build/signalsmith-loop.o"
  c++ $flags task_support/api_probe.cpp $objs -o .task-build/api_probe
  .task-build/api_probe
  test -s examples/loop_stretch.cpp
  c++ $flags examples/loop_stretch.cpp $objs -o .task-build/example
  c++ $flags task_support/example_check.cpp -o .task-build/example_check
  rm -f .task-build/loop.f64
  .task-build/example .task-build/loop.f64
  .task-build/example_check .task-build/loop.f64
fi
if [[ $mode == target ]]; then
  c++ $flags -x c++ -c task_support/driver.c -o .task-build/driver.o
c++ $flags tests/loop_stretch.cpp .task-build/driver.o $objs -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in closure sound stream; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
c++ $flags task_support/baseline.cpp -o .task-build/baseline
.task-build/baseline
