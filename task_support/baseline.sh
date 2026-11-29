#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
cc -std=c99 -O2 -I. -c smacker.c -o .task-build/smacker.o
c++ -std=c++11 -O2 -I. task_support/baseline.cpp .task-build/smacker.o -o .task-build/smk-probe
.task-build/smk-probe
echo N3037_BASELINE_OK
