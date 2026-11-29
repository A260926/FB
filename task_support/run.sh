#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/vcall_cases.c; fi
mkdir -p .task-build/obj
for source_file in src/*.c; do cc -std=c99 -DSUPPORT_64BIT_OFFSET -DDISTORM_STATIC -Iinclude -c "$source_file" -o ".task-build/obj/$(basename "${source_file%.c}").o"; done
ar rcs .task-build/libdistorm.a .task-build/obj/*.o
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Iinclude task_support/driver.c tests/vcall_cases.c .task-build/libdistorm.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in fields contexts thunks; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s examples/linux/vcall_audit.c
  cc -std=c99 -Iinclude examples/linux/vcall_audit.c .task-build/libdistorm.a -o .task-build/example
  .task-build/example
fi
cc -std=c99 -Iinclude task_support/baseline.c .task-build/libdistorm.a -o .task-build/baseline
.task-build/baseline
