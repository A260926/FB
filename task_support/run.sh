#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/layout_compare_contract.cc; fi
mkdir -p .task-build
cmake -S . -B .task-build/cmake -DENABLE_DECOMPRESSION=OFF -DBUILD_DWARFDUMP=OFF -DBUILD_DWARFGEN=OFF -DBUILD_DWARFEXAMPLE=OFF -DDO_TESTING=OFF -DCMAKE_BUILD_TYPE=Debug >.task-build/configure.log 2>&1
cmake --build .task-build/cmake --target dwarf-static -j8 >.task-build/build.log 2>&1
c++ -std=c++17 -Isrc/lib/libdwarf -I.task-build/cmake -Itask_support task_support/baseline.cc .task-build/cmake/src/lib/libdwarf/libdwarf.a -o .task-build/baseline
.task-build/baseline
if [[ $mode == target ]]; then
  test -s src/layout/layout_compare.hh
test -s src/layout/layout_compare.cc
c++ -std=c++17 -Isrc/lib/libdwarf -I.task-build/cmake -Itask_support -Isrc/layout -c src/layout/*.cc
c++ -std=c++17 -I. -Itask_support -Isrc/layout task_support/driver.c test/layout_compare_contract.cc ./*.o .task-build/cmake/src/lib/libdwarf/libdwarf.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in Relations Matching Uncertainty; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi

