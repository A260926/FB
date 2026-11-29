#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/field_index_cases.cpp; fi
build_dir=$(mktemp -d)
trap 'rm -rf "$build_dir"' EXIT
c++ -std=c++11 -Wno-multichar -I. -c avilib.cpp -o "$build_dir/avilib.o"
c++ -std=c++11 -Wno-multichar -I. -c reader.cpp -o "$build_dir/reader.o"
c++ -std=c++11 -Wno-multichar -I. -c writer.cpp -o "$build_dir/writer.o"
mkdir -p .task-build
rm -f .task-build/target
if [[ $mode == target ]]; then
  c++ -std=c++11 -Wno-multichar -I. task_support/driver.c tests/field_index_cases.cpp "$build_dir/avilib.o" "$build_dir/reader.o" "$build_dir/writer.o" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in fields layout reject compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
c++ -std=c++11 -Wno-multichar -I. task_support/baseline.cpp "$build_dir/avilib.o" "$build_dir/reader.o" "$build_dir/writer.o" -o "$build_dir/baseline"
"$build_dir/baseline" "$build_dir/smoke.avi"
