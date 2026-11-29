#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/gaussian_texture.cpp; fi
cmake -S . -B .task-build -DCMAKE_BUILD_TYPE=Release -DFASTNOISE2_TOOLS=OFF -DFASTNOISE2_TESTS=OFF -DFASTNOISE2_STRICT_FP=ON -DFASTSIMD_TESTS=OFF -DFASTSIMD_EXAMPLES=OFF
cmake --build .task-build --target task_baseline -j2
if [[ $mode == target ]]; then
  rm -f .task-build/task_target .task-build/target .task-build/CMakeFiles/task_target.dir/tests/gaussian_texture.cpp.o
cmake --build .task-build --target task_target -j2
cp .task-build/task_target .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in spectrum moments graph; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/task_baseline
