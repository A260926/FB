#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_capture_syntax.c; fi
mkdir -p .task-build
rm -f buffer.o bview.o cmd.o cursor.o editor.o mark.o uscript.o util.o main.o mle
make -s mle_vendor=1 > .task-build/build.log 2>&1
cc -std=c99 -D_GNU_SOURCE -DPCRE2_CODE_UNIT_WIDTH=8 -I. -Ivendor -Ivendor/pcre2/src -Ivendor/uthash/src task_support/baseline.c task_support/runtime.c buffer.o bview.o cmd.o cursor.o editor.o mark.o uscript.o util.o vendor/pcre2/libpcre2-8.a vendor/lua/liblua5.5.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  rm -f .task-build/target
cc -std=c99 -D_GNU_SOURCE -DPCRE2_CODE_UNIT_WIDTH=8 -I. -Ivendor -Ivendor/pcre2/src -Ivendor/uthash/src task_support/driver.c tests/task_capture_syntax.c task_support/runtime.c buffer.o bview.o cmd.o cursor.o editor.o mark.o uscript.o util.o vendor/pcre2/libpcre2-8.a vendor/lua/liblua5.5.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in capture incremental views; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
