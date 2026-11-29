#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s task_tests/signal_paths.cpp
  test -s examples/signal_paths.cpp
fi
bash task_support/build.sh
if [[ $mode == baseline ]]; then
  bash task_support/baseline.sh
elif [[ $mode == target ]]; then
  c++ -std=c++17 -I. task_support/driver.c task_tests/signal_paths.cpp -o .task-build/target
  .task-build/target >.task-build/target.log 2>&1
  cat .task-build/target.log
  for group in Registrations Callbacks Contracts; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" .task-build/target.log
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' .task-build/target.log
  for name in direct_bad callback_bad snapshot_bad; do
    bash task_support/scan.sh "task_support/cases/$name.c" >".task-build/$name.target.log"
    grep -q '^asyncSignalUnsafe|warning|' ".task-build/$name.target.log"
    [[ $(grep -c '^asyncSignalUnsafe|' ".task-build/$name.target.log") -eq 1 ]]
  done
  for name in snapshot_safe normal_safe; do
    bash task_support/scan.sh "task_support/cases/$name.c" >".task-build/$name.target.log"
    ! grep -q '^asyncSignalUnsafe|' ".task-build/$name.target.log"
  done
  c++ -std=c++17 examples/signal_paths.cpp -o .task-build/signal-demo
  .task-build/signal-demo .task-build/cmake/bin/cppcheck task_support/cases/callback_bad.c >.task-build/demo.log
  cat .task-build/demo.log
  grep -q '^asyncSignalUnsafe|warning|' .task-build/demo.log
  bash task_support/scan.sh task_support/cases/double_free.c | grep '^doubleFree|error|'
  printf 'SIGNAL_TARGET_COMPLETE\n'
else exit 2; fi
