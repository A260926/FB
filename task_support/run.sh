#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/ObservedTarget.cpp; fi
mkdir -p .task-build
c++ -std=c++14 -O1 -Wno-unknown-pragmas -Iinclude -Ithird_party/eigen task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++14 -O1 -Wno-unknown-pragmas -I. -Iinclude -Ithird_party/eigen -include DemBones/DemBones.h -x c++ task_support/driver.c tests/ObservedTarget.cpp -o .task-build/target
test -s examples/ObservedSkinning.cpp
c++ -std=c++14 -O1 -Wno-unknown-pragmas -Iinclude -Ithird_party/eigen examples/ObservedSkinning.cpp -o .task-build/example
rm -f .task-build/observed_*.obj .task-build/observed_energy.csv
.task-build/example
test -s .task-build/observed_energy.csv
found_obj=0
for file in .task-build/observed_*.obj; do test -s "$file"; found_obj=$((found_obj+1)); done
test "$found_obj" -ge 2
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in confidence temporal alternating; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
