#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/reduce_target.c; fi
cmake -S . -B .task-build -DLIBDEFLATE_BUILD_SHARED_LIB=OFF -DLIBDEFLATE_BUILD_GZIP=OFF -DLIBDEFLATE_BUILD_TESTS=OFF -DLIBDEFLATE_INSTALL=OFF
cmake --build .task-build -j2
if [[ $mode == target ]]; then
  cc -std=c11 -I. task_support/driver.c tests/reduce_target.c .task-build/libdeflate.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in trace dependency oracle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c11 -I. task_support/baseline.c .task-build/libdeflate.a -o .task-build/baseline
.task-build/baseline

if [[ $mode == target ]]; then
  cc -std=c11 -Werror=implicit-function-declaration -I. task_support/api_probe.c .task-build/libdeflate.a -o .task-build/api_probe
  .task-build/api_probe
  test -s examples/reduce_demo.c
  test -s examples/periodic_oracle.c
  cmake --build .task-build --target deflate_reduce -j2
  cc -std=c11 -I. examples/periodic_oracle.c .task-build/libdeflate.a -o .task-build/periodic_oracle
  cc -std=c11 -I. examples/reduce_demo.c .task-build/libdeflate.a -o .task-build/reduce_demo
  .task-build/periodic_oracle fixtures/noisy.deflate
  .task-build/periodic_oracle fixtures/periodic.deflate
  rm -f .task-build/rejected.deflate .task-build/rejected.deflate.json
  set +e
  .task-build/deflate_reduce --input fixtures/stored.deflate --output .task-build/rejected.deflate --max-calls 1000 --timeout-ms 1000 --oracle .task-build/periodic_oracle
  rejected=$?
  set -e
  [[ $rejected == 1 ]]
  test ! -e .task-build/rejected.deflate
  test ! -e .task-build/rejected.deflate.json
  rm -f .task-build/reduced.deflate .task-build/reduced.deflate.json .task-build/demo.log
  .task-build/reduce_demo > .task-build/demo.log
  cat .task-build/demo.log
  test -s .task-build/reduced.deflate
  test -s .task-build/reduced.deflate.json
  grep -qx 'REDUCE_DEMO_OK decoded=9 overlap=1' .task-build/demo.log
  cc -std=c11 -Werror=implicit-function-declaration -I. task_support/demo_result_probe.c .task-build/libdeflate.a -o .task-build/demo_result_probe
  .task-build/demo_result_probe
fi
