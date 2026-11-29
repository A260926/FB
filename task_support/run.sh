#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/texture_meshlets.cpp; fi
if [[ $mode == target ]]; then
 test -s src/texturefootprint.h
 test -s src/texturefootprint.cpp
 test -s examples/texture_meshlets.cpp
fi
mkdir -p .task-build
build_dir=$(mktemp -d .task-build/compile.XXXXXX)
for unit in src/*.cpp; do
 test -s "$unit"
 object="$build_dir/$(basename "${unit%.cpp}").o"
 if [[ $mode == target ]]; then
  c++ -std=c++11 -O0 -I. -Isrc -include src/texturefootprint.h -c "$unit" -o "$object"
 else
  c++ -std=c++11 -O0 -I. -Isrc -c "$unit" -o "$object"
 fi
done
ar rcs "$build_dir/library.a" "$build_dir"/*.o
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Isrc -c task_support/c_probe.c -o .task-build/c_probe.o
c++ .task-build/c_probe.o "$build_dir/library.a" -o .task-build/c_probe
.task-build/c_probe
c++ -std=c++11 -O0 -I. -Isrc task_support/probe.cpp "$build_dir/library.a" -o .task-build/probe
.task-build/probe
c++ -std=c++11 -O0 -I. -Isrc -x c++ task_support/driver.c tests/texture_meshlets.cpp -x none "$build_dir/library.a" -o .task-build/target
c++ -std=c++11 -O0 -I. -Isrc examples/texture_meshlets.cpp "$build_dir/library.a" -o .task-build/example
output_dir=$(mktemp -d)
.task-build/example "$output_dir/meshlets.txt"
c++ -std=c++11 task_support/output_check.cpp -o .task-build/output-check
.task-build/output-check "$output_dir/meshlets.txt"
c++ -std=c++11 -O0 -I. -Isrc task_support/native.cpp demo/tests.cpp "$build_dir/library.a" -o .task-build/native
.task-build/native
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in footprint budget provenance compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == baseline ]]; then
 c++ -std=c++11 -O0 -I. -Isrc task_support/baseline.cpp demo/tests.cpp "$build_dir/library.a" -o .task-build/baseline
 .task-build/baseline
fi
