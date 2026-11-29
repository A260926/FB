#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S task_support -B .task-build/codec -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build/codec --parallel 2
cc -std=c99 -O2 -Ixvidcore/src -Itask_support task_support/baseline.c task_support/sequence.c .task-build/codec/libxvidcore.a -lm -lpthread -o .task-build/xvid-probe
.task-build/xvid-probe
echo N3033_BASELINE_OK
