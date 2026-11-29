#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B .task-build -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release -DTASK_TARGET="${1:-OFF}"
cmake --build .task-build --target pbrt_exe task_baseline -j 4
