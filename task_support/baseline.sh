#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
cc -std=c99 -O2 -Iinclude src/nestegg.c test/indexing.c -lm -o .task-build/indexing
.task-build/indexing
cc -std=c99 -O2 -Iinclude src/nestegg.c task_support/projection.c -lm -o .task-build/projection-probe
.task-build/projection-probe
echo N3028_BASELINE_OK
