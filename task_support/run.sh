#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s tests/edit-timeline.test.mjs
  test -s examples/edited-recording.mjs
fi
node task_support/build.cjs
if [[ $mode == target ]]; then
  mkdir -p .task-build
  rm -f .task-build/edited-recording.mp4
  node examples/edited-recording.mjs fixtures/recording.json .task-build/edited-recording.mp4
  test -s .task-build/edited-recording.mp4
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  node --import ./task_support/taskcheck.mjs --test --test-reporter=tap tests/edit-timeline.test.mjs >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in timeline layout validation compat; do
    grep -Eq "^# TASK_GROUP ${group} checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -q '^# TASK_ALL_GROUPS_COMPLETE$' "$output_log"
fi
node task_support/baseline.mjs
