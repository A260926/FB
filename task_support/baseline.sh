#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source task_support/build.sh
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. "${objs[@]}" checks/baseline.cpp -o .task-build/baseline
.task-build/baseline
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. "${objs[@]}" Example/ExampleMain.cpp -o .task-build/upstream-example
.task-build/upstream-example
echo 'UPSTREAM_EXAMPLE PASS'
