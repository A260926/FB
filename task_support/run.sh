#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/damage.c; fi
mkdir -p .task-build
rm -f .task-build/*.o
for source_file in *.c src/*.c; do
  test -f "$source_file" || continue
  test "$source_file" != main.c || continue
  object_name=$(printf '%s' "$source_file" | tr '/.' '__')
  cc -std=c11 -O2 -I. -Isrc -c "$source_file" -o ".task-build/$object_name.o"
done
cc -std=c11 -O2 -I. -Itask_support task_support/baseline.c .task-build/*.o -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s pdmp3_damage.h
test -s pdmp3_damage.c
test -s examples/damage.c
cc -std=c11 -O2 -I. -Isrc -Itask_support task_support/driver.c tests/damage.c .task-build/*.o -lm -o .task-build/target
cc -std=c11 -O2 -I. -Isrc examples/damage.c .task-build/*.o -lm -o .task-build/example
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in validity synthesis streaming; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  rm -f .task-build/damage.wav
  .task-build/example .task-build/damage.wav
  test -s .task-build/damage.wav
fi
.task-build/baseline
