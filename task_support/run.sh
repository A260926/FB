#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/timeline_test.c; fi
make clean
make all
cc -std=c11 -O2 -I. checks/baseline.c .task-build/libadpcm.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s yma_timeline.c
cc -std=c11 -O2 -I. tests/timeline_test.c task_support/driver.c .task-build/libadpcm.a -lm -o .task-build/target
cc -std=c11 -O2 -I. checks/api_consumer.c .task-build/libadpcm.a -lm -o .task-build/consumer
.task-build/consumer
test -s examples/timeline.c
cc -std=c11 -O2 -I. examples/timeline.c .task-build/libadpcm.a -lm -o .task-build/example
rm -f .task-build/example.log
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -qx TIMELINE_EXAMPLE_OK .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in composition seeking lifetime; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
