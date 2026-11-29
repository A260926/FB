#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
# This is the install/build phase. No package manager or network fetch.
cmake -S . -B .task-build/build -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build/build --target pbrt_exe task_pfm -j "${TASK_JOBS:-4}"
echo INSTALL_COMPLETE
