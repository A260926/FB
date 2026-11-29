#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/bcode_verify.c; fi
make -s -f task_support/build.mk .task-build/libmjs.a
cc -std=c99 -DMJS_EXPOSE_PRIVATE -D_DARWIN_C_SOURCE -I. -Isrc task_support/baseline.c .task-build/libmjs.a -lm -ldl -o .task-build/baseline
cc -std=c99 -DMJS_EXPOSE_PRIVATE -D_DARWIN_C_SOURCE -I. -Isrc task_support/map_baseline.c .task-build/libmjs.a -lm -ldl -o .task-build/map_baseline
if [[ $mode == target ]]; then
  cc -std=c99 -DMJS_EXPOSE_PRIVATE -D_DARWIN_C_SOURCE -I. -Isrc task_support/driver.c checks/bcode_verify.c .task-build/libmjs.a -lm -ldl -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in decode flow ownership; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s src/mjs_bcode_verify.c
  cc -std=c99 -Werror=implicit-function-declaration -DMJS_EXPOSE_PRIVATE -D_DARWIN_C_SOURCE -I. -Isrc task_support/api_probe.c .task-build/libmjs.a -lm -ldl -o .task-build/api_probe
  .task-build/api_probe
fi
.task-build/baseline
.task-build/map_baseline
