#!/bin/bash
set -euo pipefail
export ALSOFT_CONF="$PWD/task_support/alsoft.conf" ALSOFT_LOGLEVEL=0
mkdir -p .task-build
cmake -S task_support/project -B .task-build -DCMAKE_BUILD_TYPE=Release -DTASK_TARGET=OFF >.task-build/configure.log 2>&1 || { tail -30 .task-build/configure.log; exit 1; }
cmake --build .task-build --target task_baseline --clean-first -j4 >.task-build/build.log 2>&1 || { tail -30 .task-build/build.log; exit 1; }
