#!/bin/bash
# Build and run the projection API unit checks and the visual demo.
# Usage: task_support/run_projection_checks.sh
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build/projection-demo

CC="${CC:-cc}"
CFLAGS="-std=c99 -O2 -Wall -Wextra -Wno-unused-parameter"

echo "== build projection_check =="
$CC $CFLAGS -Iinclude src/nestegg.c task_support/projection_check.c -lm \
    -o .task-build/projection_check
.task-build/projection_check

echo "== build projection_demo =="
$CC $CFLAGS -Iinclude src/nestegg.c task_support/projection_demo.c -lm \
    -o .task-build/projection_demo
.task-build/projection_demo .task-build/projection-demo

echo "== convert demo artifacts to PNG / contact sheet =="
python3 task_support/projection_visualize.py .task-build/projection-demo

echo "PROJECTION_CHECKS_OK"
