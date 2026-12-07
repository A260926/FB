#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_cases.c; fi
cmake -S . -B .task-build -DCRYPTO_LIBRARY=internal -DLIBSRTP_TEST_APPS=OFF -DBUILD_SHARED_LIBS=OFF -DENABLE_WARNINGS_AS_ERRORS=OFF && cmake --build .task-build -j 2
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Iinclude -Icrypto/include -I.task-build task_support/public_consumer.c .task-build/libsrtp3.a -o .task-build/public_consumer && .task-build/public_consumer && cc -std=c99 -I. -Iinclude -Icrypto/include -I.task-build tests/task_cases.c task_support/driver.c .task-build/libsrtp3.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -I. -Iinclude -Icrypto/include -I.task-build task_support/baseline.c .task-build/libsrtp3.a -o .task-build/baseline && .task-build/baseline
