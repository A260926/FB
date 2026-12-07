#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/output_rate.cpp; fi
mkdir -p .task-build
objects=()
for file in src/core/*.cpp src/backend/null/soloud_null.cpp; do
  object=".task-build/$(basename "${file%.cpp}").o"
  "${CXX:-c++}" -std=c++17 -O2 -DWITH_NULL -Iinclude -I. -Itask_support -c "$file" -o "$object"
  objects+=("$object")
done
ar rcs .task-build/libsoloud.a "${objects[@]}"
if [[ $mode == target ]]; then
  "${CXX:-c++}" -std=c++17 -O2 -DWITH_NULL -Iinclude -I. -Itask_support tests/output_rate.cpp task_support/driver.c .task-build/libsoloud.a -pthread -o .task-build/target
  test -s examples/output_rate.cpp
  "${CXX:-c++}" -std=c++17 -O2 -DWITH_NULL -Iinclude -I. -Itask_support examples/output_rate.cpp .task-build/libsoloud.a -pthread -o .task-build/output_rate
  rm -f .task-build/rate-switch.csv
  .task-build/output_rate .task-build/rate-switch.csv
  test -s .task-build/rate-switch.csv
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in phase cursor clock lifetime; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
"${CXX:-c++}" -std=c++17 -O2 -DWITH_NULL -Iinclude -I. -Itask_support task_support/baseline.cpp .task-build/libsoloud.a -pthread -o .task-build/baseline
.task-build/baseline
