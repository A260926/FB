#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_diffpair.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  rm -f .task-build/target
cc -std=gnu2x -Ijoe -I. task_support/driver.c tests/task_diffpair.c .task-build/production.a -lm -o .task-build/target
  output_log=$(mktemp -p "${TMPDIR:-/tmp}")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in alignment viewport lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
