#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/tlsf_asan_contract.c; fi
mkdir -p .task-build
cc -std=c99 -g -O1 -fsanitize=address -fno-omit-frame-pointer -DTLSF_ASAN=0 -I. tlsf.c task_support/baseline.c -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -g -O1 -fsanitize=address -fno-omit-frame-pointer -DTLSF_ASAN=1 -I. tlsf.c task_support/driver.c tests/tlsf_asan_contract.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in bounds realloc freelist reports; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  cc -std=c99 -g -O1 -fsanitize=address -fno-omit-frame-pointer -DTLSF_ASAN=1 -I. tlsf.c task_support/probe.c -o .task-build/probe
  ASAN_OPTIONS=detect_leaks=0 .task-build/probe
  test -s examples/asan_pool.c
  cc -std=c99 -g -O1 -fsanitize=address -fno-omit-frame-pointer -DTLSF_ASAN=1 -I. tlsf.c examples/asan_pool.c -o .task-build/example
  .task-build/example > .task-build/example.log
  cat .task-build/example.log
  grep -Eq '^ASAN_POOL requested=9 tail_poison=1 freed_poison=1$' .task-build/example.log
fi
ASAN_OPTIONS=detect_leaks=0 .task-build/baseline
