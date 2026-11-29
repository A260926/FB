#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
if [[ $mode == target ]]; then test -s tests/slice_workers_cases.c; fi
cmake -S repro -B .task-build -DCMAKE_BUILD_TYPE=Debug
cmake --build .task-build -j 4
if [[ $mode == target ]]; then
  cc -std=c99 -pthread -I. -Iinclude -Ilibmpeg2 -Irepro task_support/driver.c tests/slice_workers_cases.c .task-build/libmpeg2_local.a -o .task-build/target
  test -s examples/slice_workers_demo.c
  cc -std=c99 -pthread -I. -Iinclude -Ilibmpeg2 -Irepro examples/slice_workers_demo.c .task-build/libmpeg2_local.a -o .task-build/slice_workers_demo
  rm -f .task-build/slice-demo.log
  .task-build/slice_workers_demo testdata/normal.m2v > .task-build/slice-demo.log 2>&1
  cat .task-build/slice-demo.log
  grep -Eq '^SLICE_DEMO frames=[1-9][0-9]* native=1 converted=1$' .task-build/slice-demo.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in pixels stripes lifetime; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline testdata/normal.m2v
