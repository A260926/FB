#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/cce_decode.c; fi
cmake -S . -B .task-build -DFAAD_BUILD_CLI=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build .task-build --target faad -j2
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Iinclude -I.task-build/include -Ilibfaad tests/cce_decode.c task_support/aac_fixture.c task_support/driver.c .task-build/libfaad.a -lm -o .task-build/target
  output_log=$(mktemp 2>/dev/null || { mkdir -p .task-build/tmp && mktemp ".task-build/tmp/log.XXXXXX"; })
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in gain order history; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -Iinclude task_support/baseline.c task_support/aac_fixture.c .task-build/libfaad.a -lm -o .task-build/baseline
.task-build/baseline
