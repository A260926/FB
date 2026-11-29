#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/rtti_cases.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O2 -I. -Iinclude task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s src/rtti_inspect.cpp
  c++ -std=c++17 -O2 -I. -Iinclude -x c++ task_support/driver.c tests/rtti_cases.cpp src/rtti_inspect.cpp -o .task-build/target
  c++ -std=c++17 -O2 -I. -Iinclude task_support/api_consumer.cpp src/rtti_inspect.cpp -o .task-build/api_consumer
  ./.task-build/api_consumer
  test -s examples/rtti_demo.cpp
  c++ -std=c++17 -O2 -I. -Iinclude examples/rtti_demo.cpp src/rtti_inspect.cpp -o .task-build/example
  rm -f .task-build/example.out
  ./.task-build/example > .task-build/example.out
  cat .task-build/example.out
  grep -Fxq 'RTTI_DEMO top=0x90000000 shared_A=0x90000030' .task-build/example.out
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in graph virtual unknown compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
./.task-build/baseline
