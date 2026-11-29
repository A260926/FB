#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/linked_ids_test.cpp; fi
mkdir -p .task-build
cxx=${CXX:-clang++}
$cxx -std=c++17 -pthread -I. -Itask_support/compat sample.cpp mutex.cpp mutators/grammar/grammar.cpp mutators/grammar/grammarmutator.cpp task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
 test -s mutators/grammar/linked_ids.cpp
 test -s mutators/grammar/linked_ids.h
 test -s examples/linked_example.cpp
 $cxx -std=c++17 -pthread -I. -Itask_support/compat sample.cpp mutex.cpp mutators/grammar/grammar.cpp mutators/grammar/grammarmutator.cpp mutators/grammar/linked_ids.cpp examples/linked_example.cpp task_support/consumer.cpp -o .task-build/consumer
 rm -rf .task-build/example-output
 mkdir -p .task-build/example-output
 .task-build/consumer .task-build/example-output > .task-build/consumer.log 2>&1
 cat .task-build/consumer.log
 grep -Eq '^LINKED_PRODUCTION_COMPLETE random=128 changed=[1-9][0-9]* example=b\|b$' .task-build/consumer.log
fi
if [[ $mode == target ]]; then
  $cxx -std=c++17 -pthread -I. -Itask_support/compat sample.cpp mutex.cpp mutators/grammar/grammar.cpp mutators/grammar/grammarmutator.cpp mutators/grammar/linked_ids.cpp task_tests/linked_ids_test.cpp task_support/driver.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in linked_edit linked_codec linked_mutator; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
