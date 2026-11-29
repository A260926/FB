#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/native/test_encode_b_interval_task.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  test -s src/TinyMPGBEncoder.h
  test -s examples/EncodeBInterval/encode_b_interval.cpp
  c++ -std=c++17 -O2 -Isrc -I. task_support/driver.c test/native/test_encode_b_interval_task.cpp $(find src -name '*.cpp' -type f | sort) -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in syntax references queue; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  c++ -std=c++17 -O2 -Isrc examples/EncodeBInterval/encode_b_interval.cpp $(find src -name "*.cpp" -type f | sort) -o .task-build/demo
  .task-build/demo > .task-build/demo.log
  cat .task-build/demo.log
  grep -Fxq "B_INTERVAL_DEMO frames=7 order=0,3,1,2,6,4,5 PASS" .task-build/demo.log
fi
(cd test/native && ../../.task-build/encode_iframe && ../../.task-build/decode_bframe)
