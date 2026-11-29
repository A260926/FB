#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s testsuite/abi-fuzz/contract.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  bash task_support/build_target.sh
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in abi_oracle abi_replay abi_reduce; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  rm -rf .task-build/abi-campaign
  .task-build/abi-fuzz --seed 3016 --cases 32 --out .task-build/abi-campaign
fi
.task-build/baseline
.task-build/upstream-nested
