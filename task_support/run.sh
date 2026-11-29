#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/sweep_checks.cpp; fi
mkdir -p .task-build
c++ -std=c++14 -O2 -include task_support/compat.hpp -I. -Ivendor/glm task_support/baseline.cpp SkeletalAnimation/SkeletalModel.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
test -s SkeletalAnimation/SkinSweep.h
test -s SkeletalAnimation/SkinSweep.cpp
c++ -std=c++14 -O2 -include task_support/compat.hpp -I. -Ivendor/glm -x c++ task_support/driver.c tests/sweep_checks.cpp SkeletalAnimation/*.cpp -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in sweep first_event playback; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
