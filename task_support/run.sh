#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/test_auth_trace.c; fi
trap 'rm -rf .task-build' EXIT
bash task_support/build.sh
if [[ $mode == target ]]; then
  clang -std=gnu99 -O0 -g -fno-builtin -fsanitize-coverage=trace-pc-guard,trace-stores -I. -Isrc -Isrc/ext -c checks/write_probes.c -o .task-build/write_probes.o
clang -std=gnu99 -O0 -g -fno-builtin -I. -Isrc -Isrc/ext .task-build/trace/*.o .task-build/write_probes.o tools/auth_trace.c tools/auth_fuzz.c checks/test_auth_trace.c task_support/driver.c -o .task-build/target
clang -std=gnu99 -O0 -g -fno-builtin -I. -Isrc -Isrc/ext .task-build/trace/*.o tools/auth_trace.c tools/auth_fuzz.c tools/auth_fuzz_main.c -o .task-build/auth-fuzz
  output_log=$(mktemp 2>/dev/null) || output_log="${TMPDIR:-/tmp}/.auth-trace-output-$$"
  : >"$output_log"
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in events authentication campaign; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/testmodes --no-exec
.task-build/testchacha --no-exec
.task-build/baseline
if [[ $mode == target ]]; then .task-build/auth-fuzz campaign 17 32 .task-build/corpus; fi
