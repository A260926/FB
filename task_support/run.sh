#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/clock_bounds.c; fi
make clean all
cc -std=c99 -O2 -Isrc task_support/baseline.c .task-build/libltc.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -Isrc -I. task_support/driver.c tests/clock_bounds.c .task-build/libltc.a -lm -o .task-build/target
cc -std=c99 -O2 -Isrc task_support/consumer.c .task-build/libltc.a -lm -o .task-build/consumer
.task-build/consumer
test -s examples/clock_bounds.c
cc -std=c99 -O2 -Isrc examples/clock_bounds.c .task-build/libltc.a -lm -o .task-build/clock_demo
rm -f .task-build/clock_demo.out
.task-build/clock_demo > .task-build/clock_demo.out
cat .task-build/clock_demo.out
grep -qx 'CLOCK_DEMO decoded=8 bounded=8' .task-build/clock_demo.out
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in label_axis feasible_union recovery pcm_bridge; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
