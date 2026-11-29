#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/geodesic_contours.cpp; fi
cmake -S task_support -B .task-build -DTASK_TARGET=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build --target baseline_probe --parallel "${TASK_JOBS:-2}"
if [[ $mode == target ]]; then
  cmake -S task_support -B .task-build -DTASK_TARGET=ON -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build --target target contour_example --parallel "${TASK_JOBS:-2}"
example_dir=$(mktemp -d)
.task-build/contour_example "$example_dir/contours.obj"
test -s "$example_dir/contours.obj"
awk -f task_support/check_obj.awk "$example_dir/contours.obj"
rm -rf "$example_dir"
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in interior competition stitching; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline_probe
