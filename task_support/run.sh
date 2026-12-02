#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/alpha_target.cpp; fi
source task_support/build.sh
if [[ $mode == target ]]; then
  test -s examples/alpha_preview.cpp
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. -c task_support/driver.c -o .task-build/driver.o
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. "${objs[@]}" examples/alpha_preview.cpp -o .task-build/example
rm -f .task-build/alpha.ppm
.task-build/example .task-build/alpha.ppm
test -s .task-build/alpha.ppm
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. "${objs[@]}" .task-build/driver.o checks/alpha_target.cpp -o .task-build/target
  output_log=$(mktemp "${TMPDIR:-/tmp}/moc-target.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in coverage perspective bins; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
bash task_support/baseline.sh
