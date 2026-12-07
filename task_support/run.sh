#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/context_close.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  ${CC:-cc} -std=c11 -D_GNU_SOURCE -g -O0 -I. task_support/driver.c tests/context_close.c .task-build/quickjs.o .task-build/quickjs-libc.o .task-build/dtoa.o .task-build/libregexp.o .task-build/libunicode.o -lm -lpthread -o .task-build/target
  test -s examples/close_preview.c
  ${CC:-cc} -std=c11 -D_GNU_SOURCE -g -O0 -I. examples/close_preview.c .task-build/quickjs.o .task-build/quickjs-libc.o .task-build/dtoa.o .task-build/libregexp.o .task-build/libunicode.o -lm -lpthread -o .task-build/close-preview
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in jobs timers reentrant release; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/existing
if [[ $mode == target ]]; then
  demo_log=$(mktemp)
  .task-build/close-preview >"$demo_log" 2>&1
  cat "$demo_log"
  grep -q "^CONTEXT_CLOSE_DEMO_OK$" "$demo_log"
  rm -f "$demo_log"
fi
