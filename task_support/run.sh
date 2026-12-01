#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/s3m_fm.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -I. $(cat task_support/sources.list) task_support/driver.c checks/s3m_fm.c -o .task-build/target
  output_log=$(mktemp "${TMPDIR:-/tmp}/ibxm-target.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in instruments timing seek_compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
