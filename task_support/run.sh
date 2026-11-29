#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/linear_cases.c; fi
mkdir -p .task-build
if [[ $mode == target ]]; then
  test -s libregexp-linear.h
  test -s libregexp-linear.c
test -s examples/linear_redos.c
${CC:-cc} -std=c11 -O2 -I. cutils.c libunicode.c libregexp.c libregexp-linear.c task_support/host.c task_support/driver.c tests/linear_cases.c -o .task-build/target
${CC:-cc} -std=c11 -O2 -I. cutils.c libunicode.c libregexp.c libregexp-linear.c task_support/host.c examples/linear_redos.c -o .task-build/example
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -q "^LINEAR_DEMO_OK$" .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in priority bounds unsupported lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
bash task_support/baseline.sh
