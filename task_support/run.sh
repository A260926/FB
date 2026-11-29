#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/subsurface_target.cpp; fi
mkdir -p .task-build
"${CXX:-c++}" -std=c++17 -O2 -I. task_support/baseline.cpp -o .task-build/baseline
"${CXX:-c++}" -std=c++17 -O2 -I. task_support/image_check.cpp -o .task-build/image_check
if [[ $mode == target ]]; then
  test -s subsurface.h && test -s subsurface.cpp && test -s examples/subsurface.cpp
"${CXX:-c++}" -std=c++17 -O2 -I. -x c++ task_support/driver.c tests/subsurface_target.cpp subsurface.cpp -o .task-build/target
"${CXX:-c++}" -std=c++17 -O2 -I. examples/subsurface.cpp subsurface.cpp -o .task-build/example
rm -f .task-build/subsurface.bmp
.task-build/example .task-build/subsurface.bmp
.task-build/image_check .task-build/subsurface.bmp 96 64
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in capture lobes geometry; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
