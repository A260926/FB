#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/distance_motion.cpp; fi
mkdir -p .task-build
CXX=${CXX:-c++}
"$CXX" -std=c++17 -O1 -Wno-extra-tokens -I. -Ianimation -include animation/vec3.h -include animation/quat.h -include cstring -c animation/*.cpp
mv ./*.o .task-build/
if [[ $mode == target ]]; then
  "$CXX" -std=c++17 -O1 -I. -Ianimation task_support/driver.c tests/distance_motion.cpp .task-build/*.o -o .task-build/target
  output_log=$(mktemp .task-build/target-log.XXXXXX)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in distance handoff palette invalid; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  "$CXX" -std=c++17 -O1 -I. -Ianimation examples/distance_motion.cpp .task-build/*.o -o .task-build/distance_example
  .task-build/distance_example
fi
"$CXX" -std=c++17 -O1 -I. -Ianimation checks/baseline.cpp .task-build/*.o -o .task-build/baseline
.task-build/baseline
