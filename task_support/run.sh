#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/continuous_decode.c; fi
cmake -S . -B .task-build -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_C_FLAGS=-DILBC_CONTINUOUS_TEST
cmake --build .task-build --target ilbc -j2
if [[ $mode == target ]]; then
  cc -std=c99 -DILBC_CONTINUOUS_TEST -I. -Iilbc/interface -Isignal_processing/include -I.task-build tests/continuous_decode.c task_support/driver.c .task-build/libilbc.a -lm -lpthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in timeline loss compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -DILBC_CONTINUOUS_TEST -I. -Iilbc/interface task_support/baseline.c .task-build/libilbc.a -lm -lpthread -o .task-build/baseline
.task-build/baseline
