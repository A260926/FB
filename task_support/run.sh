#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/range_target.cpp; fi
mkdir -p .task-build; ${CXX:-c++} -std=c++17 -O2 -Iinclude task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  ${CXX:-c++} -std=c++17 -O1 -fsanitize=undefined -fno-sanitize-recover=all -I. -Iinclude checks/range_target.cpp task_support/driver.c -o .task-build/target
  # Keep the captured log inside the build dir: bare `mktemp` defaults to the
  # Darwin user temp dir (/var/folders/...) which locked-down sandboxes may
  # deny, while .task-build is writable wherever the builds run.
  output_log=.task-build/target-run.log
  : > "$output_log"
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in ranges perspective windows; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline

if [[ $mode == target ]]; then
  ${CXX:-c++} -std=c++17 -O1 -fsanitize=undefined -fno-sanitize-recover=all -Iinclude task_support/range_witness.cpp -o .task-build/range-witness
  .task-build/range-witness
  ${CXX:-c++} -std=c++17 -O1 -fsanitize=undefined -fno-sanitize-recover=all -Iinclude task_support/q_witness.cpp -o .task-build/q-witness
  .task-build/q-witness
  test -s examples/range_render.cpp
  ${CXX:-c++} -std=c++17 -O1 -Iinclude examples/range_render.cpp -o .task-build/range-example
  rm -f .task-build/range.ppm
  .task-build/range-example .task-build/range.ppm
  test -s .task-build/range.ppm
  test "$(head -c 2 .task-build/range.ppm)" = P6
  test "$(wc -c < .task-build/range.ppm)" -gt 900000
fi
