#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/coverage.cpp; fi
mkdir -p .task-build
if [[ $mode == target ]]; then
  ${CXX:-c++} -std=c++17 -O2 -I. -Iagg-src/include -Itask_support task_support/driver.c task_tests/coverage.cpp agg-src/src/agg_rasterizer_bezier_exact.cpp agg-src/src/agg_curves.cpp agg-src/src/agg_trans_affine.cpp -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in integrals topology pipeline; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  ${CXX:-c++} -std=c++17 -O2 -Iagg-src/include examples/exact_coverage.cpp agg-src/src/agg_rasterizer_bezier_exact.cpp agg-src/src/agg_curves.cpp agg-src/src/agg_trans_affine.cpp -o .task-build/example
  rm -f .task-build/exact.ppm
  .task-build/example .task-build/exact.ppm
  test -s .task-build/exact.ppm
fi
bash task_support/baseline.sh
