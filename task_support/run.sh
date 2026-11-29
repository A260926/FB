#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s tests/exact-seek.cjs
  test -s examples/exact-seek.cjs
  node task_support/check-sources.cjs
  node task_support/require-api.cjs
  demo_log=$(mktemp)
  output_log=$(mktemp)
  trap 'rm -f "$demo_log" "$output_log"' EXIT
  set +e
  node examples/exact-seek.cjs >"$demo_log" 2>&1
  demo_status=$?
  set -e
  cat "$demo_log"
  [[ $demo_status == 0 ]] || exit "$demo_status"
  grep -qx EXACT_SEEK_DEMO_OK "$demo_log"
  set +e
  node task_support/driver.cjs >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in index preroll lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
node task_support/baseline.cjs
node task_support/nonflat.cjs
node task_support/audio-ts-baseline.cjs
node task_support/decode-baseline.cjs
