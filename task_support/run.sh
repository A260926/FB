#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/cell_span.cpp; fi
mkdir -p .task-build
for unit in imgui imgui_draw imgui_tables imgui_widgets; do c++ -std=c++17 -O0 -I. -c "$unit.cpp" -o ".task-build/$unit.o"; done
c++ -std=c++17 -O0 -I. task_support/baseline.cpp .task-build/imgui.o .task-build/imgui_draw.o .task-build/imgui_tables.o .task-build/imgui_widgets.o -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++17 -O0 -I. tests/cell_span.cpp task_support/driver.c .task-build/imgui.o .task-build/imgui_draw.o .task-build/imgui_tables.o .task-build/imgui_widgets.o -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in geometry interaction borders lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
