#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/checked_free_cases.c; fi
export GOMAXPROCS=2 GOFLAGS=-p=2 CMAKE_BUILD_PARALLEL_LEVEL=2
mkdir -p .task-build
cc -std=c11 -O2 -Wall -Wextra -pthread -DMI_STATIC_LIB -DMI_OVERRIDE=0 -DMI_OSX_ZONE=0 -DMI_DEBUG=0 -DMI_GUARDED=0 -Iinclude -I. src/static.c task_support/baseline.c -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s src/checked-free.c && test -s examples/checked_free.c
common_flags="-std=c11 -O2 -Wall -Wextra -pthread -DMI_STATIC_LIB -DMI_OVERRIDE=0 -DMI_OSX_ZONE=0 -DMI_DEBUG=0 -DMI_GUARDED=0 -Iinclude -I."
cc $common_flags -DMI_CHECKED_FREE=0 src/static.c src/checked-free.c task_support/api_probe.c -o .task-build/probe-off
.task-build/probe-off
cc $common_flags -DMI_CHECKED_FREE=1 src/static.c src/checked-free.c task_support/api_probe.c -o .task-build/probe-on
.task-build/probe-on
cc $common_flags -DMI_CHECKED_FREE=1 -c src/static.c -o .task-build/example-allocator.o
cc $common_flags -DMI_CHECKED_FREE=1 -Dmi_free_checked=mi_free_checked_impl -c src/checked-free.c -o .task-build/example-checked.o
cc $common_flags -DMI_CHECKED_FREE=1 -Dmain=task_example_main -c examples/checked_free.c -o .task-build/example-main.o
cc $common_flags -DMI_CHECKED_FREE=1 task_support/example_driver.c .task-build/example-allocator.o .task-build/example-checked.o .task-build/example-main.o -o .task-build/example
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -qx CHECKED_FREE_EXAMPLE_OK .task-build/example.log
cc $common_flags -DMI_CHECKED_FREE=1 src/static.c src/checked-free.c task_support/driver.c test/checked_free_cases.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in addresses lifecycle threads; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
