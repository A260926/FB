#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/progressive.cpp; fi
mkdir -p .task-build
cc -std=c99 -O2 -Isrc -c src/libdeflate.c -o .task-build/libdeflate.o
c++ -std=c++17 -O2 -Isrc -c src/ofbx.cpp -o .task-build/ofbx.o
c++ -std=c++17 -O2 -Isrc -Itask_support task_support/baseline.cpp .task-build/ofbx.o .task-build/libdeflate.o -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s src/ofbx_morph.cpp
c++ -std=c++17 -O2 -Isrc -c src/ofbx_morph.cpp -o .task-build/morph.o
c++ -std=c++17 -O2 -Isrc -Itask_support task_support/consumer.cpp .task-build/morph.o .task-build/ofbx.o .task-build/libdeflate.o -o .task-build/consumer
.task-build/consumer
c++ -std=c++17 -O2 -I. -Isrc task_support/driver.c checks/progressive.cpp .task-build/morph.o .task-build/ofbx.o .task-build/libdeflate.o -o .task-build/target
test -s examples/progressive.cpp
c++ -std=c++17 -O2 -Isrc -Itask_support examples/progressive.cpp .task-build/morph.o .task-build/ofbx.o .task-build/libdeflate.o -o .task-build/example
rm -f .task-build/progressive.obj
.task-build/example .task-build/progressive.obj
test -s .task-build/progressive.obj
awk '$1=="v" {v++} $1=="f" {f++} END {exit !(v>=3 && f>=1)}' .task-build/progressive.obj
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in events deformation ownership; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
