#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/temporal_task.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  test -s doc/example/temporal_preview.cpp
  c++ -std=c++17 -O1 -pthread -Isrc -Isrc/zimg -Isrc/zimg/api -Igraphengine/include -I. -DGRAPHENGINE_IMPL_NAMESPACE=zimg task_support/driver.c test/temporal_task.cpp .task-build/libzimg.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in pixels pipeline buffering; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  c++ -std=c++17 -O1 -pthread -Isrc/zimg/api doc/example/temporal_preview.cpp .task-build/libzimg.a -o .task-build/demo
  .task-build/demo > .task-build/demo.log
  cat .task-build/demo.log
  grep -Fxq "TEMPORAL_DEMO top=PASS bottom=PASS yuv420=PASS" .task-build/demo.log
fi
.task-build/baseline
