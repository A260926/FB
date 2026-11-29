#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/pivot_cases.c; fi
mkdir -p .task-build
if [[ $mode == target ]]; then
  test -s include/pivot.h
  compgen -G "src/pivot_*.c" >/dev/null
  test -s examples/linux/pivot_audit.c
${CC:-cc} -std=c11 -O2 -I. -Iinclude src/*.c task_support/driver.c tests/pivot_cases.c -o .task-build/target
${CC:-cc} -std=c11 -O2 -I. -Iinclude src/*.c examples/linux/pivot_audit.c -o .task-build/example
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -q "^PIVOT_DEMO_OK$" .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in pointers overwrites paths limits; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
bash task_support/baseline.sh
