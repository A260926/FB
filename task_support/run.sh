#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/patch_target.cpp; fi
source task_support/build.sh
if [[ $mode == target ]]; then
  test -s src/Render/Software/TrimmedPatchSoft.h
test -s src/Render/Software/TrimmedPatchSoft.cpp
c++ "${flags[@]}" task_support/api_consumer.cpp task_support/driver.c checks/patch_target.cpp "${objects[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in roots trim_visibility pipeline failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
