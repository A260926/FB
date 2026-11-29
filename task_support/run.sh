#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/bandlimited.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -I. tests/bandlimited.c task_support/driver.c .task-build/libplayer.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in Events History Compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline

if [[ $mode == target ]]; then
 cc -std=c99 -Werror=implicit-function-declaration -O2 -I. task_support/probe.c .task-build/libplayer.a -lm -o .task-build/probe
 .task-build/probe
 test -s examples/bandlimited.c
 cc -std=c99 -Werror=implicit-function-declaration -O2 -I. examples/bandlimited.c .task-build/libplayer.a -lm -o .task-build/example
 rm -f .task-build/example.pcm
 .task-build/example .task-build/example.pcm
 test -s .task-build/example.pcm
 .task-build/probe .task-build/example.pcm
fi
