#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/motion_route.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O1 -I. task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s motion_route.h
test -s motion_route.cpp
test -s examples/motion_route.cpp
c++ -std=c++17 -O1 -I. -x c++ task_support/target_unity.cpp task_support/driver.c -o .task-build/target
c++ -std=c++17 -O1 -I. -include motion_route.cpp examples/motion_route.cpp -o .task-build/example
rm -f .task-build/route.svg
.task-build/example .task-build/route.svg > .task-build/example.log
cat .task-build/example.log
grep -q "^ROUTE_DEMO_COMPLETE$" .task-build/example.log
test -s .task-build/route.svg
grep -q "<svg" .task-build/route.svg
grep -q "<polygon" .task-build/route.svg
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in placement search skinning; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
