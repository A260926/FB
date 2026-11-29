#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/implicit.c; fi
mkdir -p .task-build
extra_libs=(-lm)
if [[ $(uname -s) == Linux ]]; then extra_libs=(-lm -ldl); fi
${CC:-cc} -std=c99 -O2 -I. -IExampleAndTestDeps -c ExampleAndTestDeps/GL/gl3w.c -o .task-build/gl3w.o
if [[ $mode == target ]]; then
  test -s Tarp/TarpImplicit.h
  ${CC:-cc} -std=c99 -O2 -DTARP_ENABLE_IMPLICIT -I. -IExampleAndTestDeps -c task_support/tarp.c -o .task-build/tarp.o
fi
if [[ $mode == target ]]; then
  ${CC:-cc} -std=c99 -O2 -I. -Itask_support -IExampleAndTestDeps task_support/driver.c task_tests/implicit.c .task-build/tarp.o .task-build/gl3w.o "${extra_libs[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in algebra winding reuse; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  ${CC:-cc} -std=c99 -O2 -I. -IExampleAndTestDeps examples/implicit.c .task-build/tarp.o .task-build/gl3w.o "${extra_libs[@]}" -o .task-build/example
  rm -f .task-build/implicit.ppm
  .task-build/example .task-build/implicit.ppm
  test -s .task-build/implicit.ppm
fi
bash task_support/baseline.sh
