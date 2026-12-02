#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
if [[ $mode == target ]]; then test -s tests/rehuff_cases.c; fi
cmake -S repro -B .task-build -DCMAKE_BUILD_TYPE=Debug
cmake --build .task-build -j 4
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Iinclude -Ilib -Ivendor/ogg/include -I.task-build/ogg/include task_support/driver.c tests/rehuff_cases.c .task-build/libtheora_local.a .task-build/ogg/libogg.a -lm -o .task-build/target
  test -s examples/rehuff_demo.c
  cc -std=c99 -I. -Iinclude -Ilib -Ivendor/ogg/include -I.task-build/ogg/include examples/rehuff_demo.c .task-build/libtheora_local.a .task-build/ogg/libogg.a -lm -o .task-build/rehuff_demo
  rm -f .task-build/rehuff-output.ogv .task-build/rehuff-demo.log
  .task-build/rehuff_demo .task-build/rehuff-output.ogv > .task-build/rehuff-demo.log 2>&1
  cat .task-build/rehuff-demo.log
  test -s .task-build/rehuff-output.ogv
  grep -Eq '^REHUFF_DEMO frames=[1-9][0-9]* changed=[1-9][0-9]*$' .task-build/rehuff-demo.log
  output_log=.task-build/target-run.log
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in codebooks tokens pictures; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
