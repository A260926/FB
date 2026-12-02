#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/mixed_target.cpp; fi
mkdir -p .task-build
"${CXX:-c++}" -std=c++17 -O2 -pthread -I. -c task_support/library.cpp -o .task-build/library.o
if [[ $mode == target ]]; then
  test -s tiny_bvh_mixed.h && test -s tiny_bvh_mixed.cpp && test -s examples/mixed_preview.cpp
  # Optional production sources in task_src/; kept as a string so that
  # 'set -u' is happy when the directory is empty or missing.
  extra=""
  for src in task_src/*.cpp; do [[ -f "$src" ]] && extra="$extra $src"; done
  "${CXX:-c++}" -std=c++17 -O2 -pthread -I. -c task_support/driver.c -o .task-build/driver.o
  "${CXX:-c++}" -std=c++17 -O2 -pthread -I. .task-build/library.o tiny_bvh_mixed.cpp $extra examples/mixed_preview.cpp -o .task-build/example
  rm -f .task-build/mixed.ppm
  .task-build/example .task-build/mixed.ppm
  test -s .task-build/mixed.ppm
  "${CXX:-c++}" -std=c++17 -O2 -pthread -I. .task-build/library.o .task-build/driver.o tiny_bvh_mixed.cpp $extra tests/mixed_target.cpp -o .task-build/target
  output_log=$(mktemp "${TMPDIR:-/tmp}/mixed_target.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in precision refresh pipeline; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
bash task_support/baseline.sh
