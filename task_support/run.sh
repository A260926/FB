#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/contiguous_scan_contract.c; fi
mkdir -p .task-build
make -f task_support/library.mk -j2 .task-build/libyara.a >.task-build/build.log 2>&1
cc -std=gnu11 -DHAVE_STDBOOL_H=1 -Ilibyara/include -Itask_support task_support/baseline.c .task-build/libyara.a -pthread -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s libyara/re_stream.c
cc -std=gnu11 -DHAVE_STDBOOL_H=1 -I. -Ilibyara/include task_support/driver.c tests/contiguous_scan_contract.c .task-build/libyara.a -pthread -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in Priority Boundaries Lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
