#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/path_epoch.cpp; fi
if [[ $mode == target ]]; then test -s code/PathEpoch.h; test -s code/PathEpoch.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  lib=$(cat .task-build/library-path)
c++ -std=c++17 -Icode -I. -include code/PathEpoch.h task_support/api_probe.cpp task_support/packet_owner.cpp "$lib" -lpthread -o .task-build/api_probe
.task-build/api_probe
test -s examples/path_epoch.cpp
c++ -std=c++17 -Icode -I. examples/path_epoch.cpp task_support/packet_owner.cpp "$lib" -lpthread -o .task-build/example
.task-build/example
c++ -std=c++17 -Icode -I. task_support/driver.c task_tests/path_epoch.cpp task_support/packet_owner.cpp "$lib" -lpthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in accounting feedback restart; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
