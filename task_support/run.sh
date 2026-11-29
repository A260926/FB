#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/ctpoly_cases.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  test -s src/ctpoly.c
  cc -std=gnu99 -fwrapv -O1 -I. -Isrc task_support/driver.c tests/ctpoly_cases.c .task-build/libntru.a -lm -o .task-build/target
  cc -std=gnu99 -fwrapv -O1 -I. -Isrc task_support/api_consumer.c .task-build/libntru.a -lm -o .task-build/api_consumer
  ./.task-build/api_consumer
  test -s examples/ctpoly_demo.c
  cc -std=gnu99 -fwrapv -O1 -I. -Isrc examples/ctpoly_demo.c .task-build/libntru.a -lm -o .task-build/example
  rm -f .task-build/example.out
  ./.task-build/example > .task-build/example.out
  cat .task-build/example.out
  grep -Fxq 'CTPOLY_DEMO coefficients=11 verified' .task-build/example.out
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in values product schedule integration; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
./.task-build/baseline
