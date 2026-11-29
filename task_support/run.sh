#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/interpolation_target.cpp; fi
mkdir -p .task-build; bash task_support/build.sh task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  bash task_support/build.sh checks/interpolation_target.cpp task_support/driver.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in origins calls compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
bash task_support/baseline.sh

if [[ $mode == target ]]; then
  bash task_support/build.sh task_support/interpolation_smoke.cpp -o .task-build/interpolation-smoke
  .task-build/interpolation-smoke
  test -s examples/reinterpolate.cpp
  bash task_support/build.sh examples/reinterpolate.cpp -o .task-build/interpolation-example
  rm -rf .task-build/interpolation-output
  mkdir -p .task-build/interpolation-output
  .task-build/interpolation-example .task-build/interpolation-output
  for f in sample centroid snapped; do
    test -s .task-build/interpolation-output/$f.glsl
    grep -q '^#version 400' .task-build/interpolation-output/$f.glsl
  done
  grep -q interpolateAtSample .task-build/interpolation-output/sample.glsl
  grep -q interpolateAtCentroid .task-build/interpolation-output/centroid.glsl
  grep -q interpolateAtOffset .task-build/interpolation-output/snapped.glsl
fi
