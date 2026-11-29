#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/unwind_rewrite_cases.cpp; fi
mkdir -p .task-build
c++ -w -std=c++17 -I. task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s coffi/unwind_rewrite.hpp
test -s coffi/unwind_rewrite.cpp
c++ -w -std=c++17 -I. task_support/api_consumer.cpp coffi/unwind_rewrite.cpp -o .task-build/api-consumer
.task-build/api-consumer
c++ -w -std=c++17 -I. tests/unwind_rewrite_cases.cpp task_support/driver.c coffi/unwind_rewrite.cpp -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in sharing chains boundaries; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
if [[ $mode == target ]]; then
  test -s examples/unwind_rewrite.cpp
  c++ -w -std=c++17 -I. examples/unwind_rewrite.cpp coffi/unwind_rewrite.cpp -o .task-build/example
  example_output=$(.task-build/example)
  printf '%s\n' "$example_output"
  printf '%s\n' "$example_output" | grep -Eq '^UNWIND_EXAMPLE records=[1-9][0-9]*$'
fi
