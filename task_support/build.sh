#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
target_option=OFF
if [[ ${1:-baseline} == target ]]; then
 test -s Horde3D/Source/Horde3DEngine/egPhaseSync.h
 test -s Horde3D/Source/Horde3DEngine/egPhaseSync.cpp
 test -s examples/phase_sync.cpp
 target_option=ON
fi
cmake -S task_support -B .task-build -DCMAKE_BUILD_TYPE=Release -DTASK_TARGET="$target_option"
cmake --build .task-build --clean-first -j 4
