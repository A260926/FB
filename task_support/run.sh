#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/trace.cpp; fi
mkdir -p .task-build
c++ -std=c++11 -O1 -I. task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s src.cmd/SimplifyTrace.h
test -s src.cmd/SimplifyTrace.cpp
test -s examples/trace.cpp
c++ -std=c++11 -O1 -I. -include src.cmd/SimplifyTrace.h -c src.cmd/SimplifyTrace.cpp -o .task-build/trace.o
c++ -std=c++11 -O1 -I. -include src.cmd/SimplifyTrace.h task_support/api_consumer.cpp .task-build/trace.o -o .task-build/api-consumer
.task-build/api-consumer
c++ -std=c++11 -I. -x c++ -c task_support/driver.c -o .task-build/driver.o
c++ -std=c++11 -O1 -I. -include src.cmd/SimplifyTrace.h task_tests/trace.cpp .task-build/driver.o .task-build/trace.o -o .task-build/target
c++ -std=c++11 -O1 -I. -include src.cmd/SimplifyTrace.h examples/trace.cpp .task-build/trace.o -o .task-build/example
example_dir=$(mktemp -d .task-build/example.XXXXXX)
.task-build/example "$example_dir"
test -s "$example_dir/trace.txt"
awk '$1=="faces" && $2+0>0 {a=1} $1=="position_gradient" && $2+0>0 {b=1} $1=="uv_gradient" && $2+0>0 {c=1} END {exit !(a&&b&&c)}' "$example_dir/trace.txt"
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in forward adjoint ownership compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
