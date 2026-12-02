#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s checks/target.cpp
  test -s webgl/ltc_quad_aniso.html
  rm -f fit/results/aniso.js .task-build/aniso-grid.ppm
fi
mkdir -p .task-build
if [[ $mode == target ]]; then
  bash task_support/build-target.sh
  mkdir -p .task-build
  output_log=".task-build/target-$$.log"
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in brdf gauge fit runtime; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s fit/results/aniso.js
  test -s .task-build/aniso-grid.ppm
  magic=$(head -c 2 .task-build/aniso-grid.ppm)
  case "$magic" in
    P3|P6) ;;
    *) exit 6 ;;
  esac
fi
bash task_support/baseline.sh
