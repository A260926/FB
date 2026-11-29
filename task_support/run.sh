#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/near_lossless.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  c++ -std=c++11 -O2 -I. -Icodec tests/near_lossless.cpp task_support/driver.c .task-build/libalac.a -o .task-build/target
  c++ -std=c++11 -O2 -I. -Icodec task_support/api_probe.cpp .task-build/libalac.a -o .task-build/api_probe
  .task-build/api_probe
  test -s examples/near_lossless.cpp
  c++ -std=c++11 -O2 -I. -Icodec -Itask_support examples/near_lossless.cpp .task-build/libalac.a -o .task-build/demo
  c++ -std=c++11 -O2 -I. -Icodec task_support/verify_demo.cpp .task-build/libalac.a -o .task-build/verify_demo
  rm -f .task-build/demo.alac
  .task-build/demo .task-build/demo.alac
  test -s .task-build/demo.alac
  .task-build/verify_demo .task-build/demo.alac
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in predictor entropy packets; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
