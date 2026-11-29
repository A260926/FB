#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/texture_derivatives.cpp; fi
cmake -S . -B .task-build -DPTEX_BUILD_SHARED_LIBS=OFF -DPTEX_BUILD_DOCS=OFF -DPTEX_VER=v2.4.X -DPTEX_SHA=01fabe4a857683c08b7c9368f617e850292c0ec3
cmake --build .task-build -j2
if [[ $mode == target ]]; then
  c++ -std=c++17 -DPTEX_STATIC -I. -Isrc/ptex -c tests/texture_derivatives.cpp -o .task-build/target-cases.o
c++ -x c++ -std=c++17 -I. -c task_support/driver.c -o .task-build/target-driver.o
c++ .task-build/target-cases.o .task-build/target-driver.o .task-build/src/ptex/libPtex.a .task-build/vendor/libdeflate/libdeflate.a -pthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in local topology compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
ctest --test-dir .task-build --output-on-failure -j1 -R "^(wtest|rtest|ftest|halftest)$"
