#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/stretch700c.c; fi
cmake -S . -B .task-build -DBUILD_SHARED_LIBS=OFF -DUNITTEST=OFF -DLPCNET=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-DTASK_OBSERVE > .task-build-config.log 2>&1
cmake --build .task-build --target codec2 -j 2 > .task-build-compile.log 2>&1
${CC:-cc} -std=c99 -I. -Isrc -I.task-build -I.task-build/src task_support/baseline.c .task-build/src/libcodec2.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  ${CC:-cc} -std=c99 -DTASK_OBSERVE -I. -Isrc -I.task-build -I.task-build/src task_support/driver.c tests/stretch700c.c .task-build/src/libcodec2.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in Trajectory Synthesis Streaming; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
