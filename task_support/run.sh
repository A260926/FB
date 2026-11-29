#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ "$mode" == target ]]; then
  test -s tests/target-switch.cjs
  test -s examples/target-switch.cjs
  output=$(mktemp)
  trap 'rm -f "$output"' EXIT
  node task_support/run-target.cjs >"$output" 2>&1 || { cat "$output"; exit 1; }
  cat "$output"
  for group in candidates events playout; do
    grep -Eq "^GROUP $group cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output"
elif [[ "$mode" != baseline ]]; then
  exit 2
fi
node task_support/baseline.cjs
