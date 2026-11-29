#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/unswitch_target.cpp; fi
if [[ $mode == target ]]; then
 test -s src/glsl/nir_unswitch.h && test -s src/glsl/nir_unswitch.cpp && test -s examples/unswitch.cpp
 cmake -S task_support -B .task-build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DTASK_TARGET=ON
else
 cmake -S task_support -B .task-build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DTASK_TARGET=OFF
fi
cmake --build .task-build --parallel 4
if [[ $mode == target ]]; then
  cp .task-build/task_target .task-build/target
.task-build/task_api
mkdir -p .task-build/example-output
rm -f .task-build/example-output/ordinary.glsl .task-build/example-output/unswitched.glsl .task-build/example-output/unswitched.metal .task-build/example-output/report.txt
.task-build/task_example .task-build/example-output
.task-build/task_artifacts .task-build/example-output
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in eligibility ssa execution; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/task_baseline
ctest --test-dir .task-build/upstream -R test_runner --output-on-failure
