#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/memo_cases.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -UNDEBUG -I. -Iinclude task_support/driver.c tests/memo_cases.c .task-build/libtre.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in equivalence capture_keys work; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  cc -std=c99 -UNDEBUG -Iinclude task_support/api_smoke.c .task-build/libtre.a -o .task-build/api-smoke
  .task-build/api-smoke
  test -s examples/memo_redos.c
  rm -f .task-build/memo-demo .task-build/memo-demo.stdout
  cc -std=c99 -UNDEBUG -Iinclude examples/memo_redos.c .task-build/libtre.a -o .task-build/memo-demo
  .task-build/memo-demo > .task-build/memo-demo.stdout
  cat .task-build/memo-demo.stdout
  grep -qx MEMO_DEMO_OK .task-build/memo-demo.stdout
fi
.task-build/baseline
