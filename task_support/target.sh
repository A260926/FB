#!/bin/bash
set -euo pipefail
export ALSOFT_CONF="$PWD/task_support/alsoft.conf" ALSOFT_LOGLEVEL=0
test -s core/sourceenvelope.cpp
test -s core/sourceenvelope.h
test -s examples/source_envelope_render.cpp
cmake -S task_support/project -B .task-build -DCMAKE_BUILD_TYPE=Release -DTASK_TARGET=ON >.task-build/target-configure.log 2>&1 || { tail -30 .task-build/target-configure.log; exit 1; }
cmake --build .task-build --target task_api_consumer task_example task_cases task_baseline --clean-first -j4 >.task-build/target-build.log 2>&1 || { tail -30 .task-build/target-build.log; exit 1; }
.task-build/task_api_consumer
rm -f .task-build/example.pcm
.task-build/task_example .task-build/example.pcm
test -s .task-build/example.pcm
test "$(wc -c < .task-build/example.pcm)" -ge 256
cp .task-build/task_cases .task-build/target
