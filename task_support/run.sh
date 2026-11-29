#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/bounded_render.c; fi
make -s all
cc -std=c99 -D_POSIX_C_SOURCE=200809L -Isrc -Iinclude -Itask_support task_support/baseline.c .task-build/libdemangle.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -D_POSIX_C_SOURCE=200809L -Isrc -Iinclude -Itask_support task_support/api_consumer.c .task-build/libdemangle.a -lm -o .task-build/api_consumer
  .task-build/api_consumer
  test -s examples/bounded_render.c
  cc -std=c99 -D_POSIX_C_SOURCE=200809L -Isrc -Iinclude examples/bounded_render.c .task-build/libdemangle.a -lm -o .task-build/example
  rm -f .task-build/example.txt
  .task-build/example .task-build/example.txt
  test -s .task-build/example.txt
  test "$(cat .task-build/example.txt)" = 'BOUNDED_RENDER_OK bytes=6 text=f(int)'
  cc -std=c99 -D_POSIX_C_SOURCE=200809L -I. -Isrc -Iinclude checks/bounded_render.c task_support/driver.c .task-build/libdemangle.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in layout graph entry; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
