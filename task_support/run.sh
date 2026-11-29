#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/repack.c; fi
rm -rf .task-build/obj .task-build/libatrac9.a
mkdir -p .task-build/obj
for f in C/src/*.c; do cc -std=c99 -O2 -IC/src -I. -c "$f" -o ".task-build/obj/$(basename "${f%.c}").o"; done
ar rcs .task-build/libatrac9.a .task-build/obj/*.o
cc -std=c99 -O2 -I. task_support/baseline.c .task-build/libatrac9.a -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s examples/repack.c
cc -std=c99 -O2 -Werror=implicit-function-declaration -Werror=incompatible-function-pointer-types -I. -IC/src task_support/driver.c task_support/api_probe.c tests/repack.c .task-build/libatrac9.a -lm -o .task-build/target
cc -std=c99 -O2 -I. -IC/src examples/repack.c .task-build/libatrac9.a -lm -o .task-build/repack-example
rm -f .task-build/repacked.pcm
.task-build/repack-example .task-build/repacked.at9 .task-build/repacked.pcm
test -s .task-build/repacked.at9
test -s .task-build/repacked.pcm
test "$(wc -c < .task-build/repacked.pcm | tr -d ' ')" -eq 3072
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in dependencies coding atomic; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
