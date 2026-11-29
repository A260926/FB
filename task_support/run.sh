#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s tests/target.cjs
  test -s src/js/displaced-surface.cjs
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  node task_support/target-driver.cjs >"$output_log" 2>&1
  cat "$output_log"
  for group in Displacement Seams Refinement; do
    grep -Eq "^GROUP ${group} checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE checks=[1-9][0-9]*$' "$output_log"
  test -s examples/displacement.cjs
  example_dir=$(mktemp -d)
  trap 'rm -f "$output_log"; rm -rf "$example_dir"' EXIT
  node examples/displacement.cjs "$example_dir"
  node task_support/output-check.cjs "$example_dir"
fi
node task_support/baseline.cjs
