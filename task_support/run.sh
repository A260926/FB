#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) echo 'mode must be baseline or target' >&2; exit 2;; esac
# This directory is always recreated from the current source root.
rm -rf .task-build
mkdir .task-build
if [[ $mode == target ]]; then
  for path in src/Cooperative.cpp include/rapidcheck/cooperative.h test/cooperative_contract.cpp examples/cooperative_demo.cpp; do
    [[ -s $path ]] || { echo "TARGET_MISSING $path" >&2; exit 1; }
  done
fi
while IFS= read -r srcfile; do
  printf '#include "../%s"\n' "$srcfile" >> .task-build/library.cpp
done < <(find src -type f -name '*.cpp' ! -path 'src/Cooperative.cpp' | LC_ALL=C sort)
"${CXX:-c++}" -std=c++11 -O0 -Iinclude -Isrc -c .task-build/library.cpp -o .task-build/library.o
ar rcs .task-build/librapidcheck.a .task-build/library.o
"${CXX:-c++}" -std=c++11 -O0 -Iinclude -Isrc task_support/baseline.cpp .task-build/librapidcheck.a -o .task-build/baseline
run_checked() {
  local label=$1; shift
  local log=".task-build/$label.log"
  local status=0
  "$@" >"$log" 2>&1 || status=$?
  cat "$log"
  [[ $status == 0 ]] || return "$status"
  case "$label" in
    fixed) grep -qx 'FIXED_CONSUMER_COMPLETE' "$log";;
    example) grep -qx 'COOPERATIVE_EXAMPLE_RETURNED' "$log";;
    tests)
      for group in exploration reduction replay; do
        grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$log" || return 1
      done
      grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$log";;
  esac
}
if [[ $mode == target ]]; then
  # An explicit object is required. Inline/header-only substitutes cannot hide a missing production unit.
  "${CXX:-c++}" -std=c++11 -O0 -Iinclude -Isrc -c src/Cooperative.cpp -o .task-build/cooperative.o
  "${CXX:-c++}" -std=c++11 -O0 -Itask_support -Iinclude task_support/fixed_consumer.cpp .task-build/cooperative.o .task-build/librapidcheck.a -o .task-build/fixed
  "${CXX:-c++}" -std=c++11 -O0 -I. -Itask_support -Iinclude -Isrc examples/cooperative_demo.cpp task_support/example_main.cpp .task-build/cooperative.o .task-build/librapidcheck.a -o .task-build/example
  cp task_support/driver.c .task-build/driver.cpp
  "${CXX:-c++}" -std=c++11 -O0 -I. -Itask_support -Iinclude -Isrc test/cooperative_contract.cpp .task-build/driver.cpp .task-build/cooperative.o .task-build/librapidcheck.a -o .task-build/target
  run_checked tests .task-build/target
  run_checked example .task-build/example
  run_checked fixed .task-build/fixed
fi
.task-build/baseline
