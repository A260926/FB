#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/spherical.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O2 -Iinclude task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s src/spherical.cpp
c++ -std=c++17 -O2 -Iinclude -c src/spherical.cpp -o .task-build/spherical.o
c++ -std=c++17 -O2 -Iinclude task_support/consumer.cpp .task-build/spherical.o -o .task-build/consumer
.task-build/consumer
c++ -std=c++17 -O2 -I. -Iinclude task_support/driver.c checks/spherical.cpp .task-build/spherical.o -o .task-build/target
test -s examples/spherical.cpp
c++ -std=c++17 -O2 -Iinclude examples/spherical.cpp .task-build/spherical.o -o .task-build/example
rm -f .task-build/spherical.obj
.task-build/example .task-build/spherical.obj
test -s .task-build/spherical.obj
awk '$1=="v" {v++} $1=="vt" {t++} $1=="f" {f++} END {exit !(v>=3 && t>=3 && f>=1)}' .task-build/spherical.obj
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in surface texture limits; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
