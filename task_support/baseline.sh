#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
cmake -S . -B .task-build/cmake -DBUILD_TESTS=OFF -DBUILD_APPS=OFF -DENABLE_ASSEMBLY=OFF -DHIGH_BITDEPTH=ON -DXVC_TARGET_ARCH="$(uname -m)" -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build .task-build/cmake --target xvc_enc_lib xvc_dec_lib -j 2
c++ -std=c++11 -O1 -Isrc -Itask_support task_support/baseline.cc .task-build/cmake/src/libxvcenc.a .task-build/cmake/src/libxvcdec.a -pthread -o .task-build/baseline
.task-build/baseline
echo N3034_BASELINE_OK
