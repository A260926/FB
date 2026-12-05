#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/spatial_navigation.cpp; fi
mkdir -p .task-build
cmake -S . -B .task-build/lib -DFTXUI_BUILD_TESTS=OFF -DFTXUI_BUILD_EXAMPLES=OFF -DFTXUI_BUILD_DOCS=OFF -DFTXUI_ENABLE_INSTALL=OFF -DFTXUI_ENABLE_CCACHE=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build/lib --parallel 4
if [[ $mode == target ]]; then
  rm -f .task-build/target
c++ -std=c++17 -Iinclude -I. -Itask_support task_support/driver.c tests/spatial_navigation.cpp .task-build/lib/libftxui-component.a .task-build/lib/libftxui-dom.a .task-build/lib/libftxui-screen.a -pthread -o .task-build/target
test -s examples/component/spatial_navigation.cpp
rm -f .task-build/spatial-demo
c++ -std=c++17 -Iinclude examples/component/spatial_navigation.cpp .task-build/lib/libftxui-component.a .task-build/lib/libftxui-dom.a .task-build/lib/libftxui-screen.a -pthread -o .task-build/spatial-demo
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in geometry eligibility events lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
c++ -std=c++17 -Iinclude task_support/baseline.cpp .task-build/lib/libftxui-component.a .task-build/lib/libftxui-dom.a .task-build/lib/libftxui-screen.a -pthread -o .task-build/baseline
.task-build/baseline
