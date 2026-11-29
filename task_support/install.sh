#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B .task-build -DYOCTO_APPS=OFF -DYOCTO_OPENGL=OFF -DYOCTO_EMBREE=OFF -DYOCTO_DENOISE=OFF -DYOCTO_CUDA=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DTASK_TARGET="${1:-OFF}"
cmake --build .task-build --target task_baseline -j 4
