#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_cases.cpp; fi
cmake -S . -B .task-build -DFTXUI_ENABLE_INSTALL=OFF -DFTXUI_BUILD_DOCS=OFF -DFTXUI_BUILD_TESTS=OFF -DFTXUI_BUILD_EXAMPLES=OFF -DFTXUI_ENABLE_CCACHE=OFF -DCMAKE_BUILD_TYPE=Release && cmake --build .task-build -j 2
if [[ $mode == target ]]; then
  test -s examples/task_paste.cpp && c++ -std=c++20 -Iinclude -Isrc -I. task_support/contract.cpp .task-build/libftxui-component.a .task-build/libftxui-dom.a .task-build/libftxui-screen.a -pthread -o .task-build/contract && .task-build/contract && c++ -std=c++20 -Iinclude -Isrc -I. examples/task_paste.cpp .task-build/libftxui-component.a .task-build/libftxui-dom.a .task-build/libftxui-screen.a -pthread -o .task-build/example && .task-build/example | grep PASTE_UNDO_DEMO_OK && c++ -std=c++20 -Iinclude -Isrc -I. -x c++ task_support/driver.c tests/task_cases.cpp -x none .task-build/libftxui-component.a .task-build/libftxui-dom.a .task-build/libftxui-screen.a -pthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
c++ -std=c++20 -Iinclude -Isrc -I. task_support/baseline.cpp .task-build/libftxui-component.a .task-build/libftxui-dom.a .task-build/libftxui-screen.a -pthread -o .task-build/baseline && .task-build/baseline
