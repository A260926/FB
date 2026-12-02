#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -O2 -std=c++17 -I. task_support/baseline.cpp imgui.cpp imgui_draw.cpp imgui_tables.cpp imgui_widgets.cpp -o "$out/check"; "$out/check"
c++ -O2 -std=c++17 -I. task_support/exclusion_test.cpp imgui.cpp imgui_draw.cpp imgui_tables.cpp imgui_widgets.cpp -o "$out/exclusion"; "$out/exclusion"
