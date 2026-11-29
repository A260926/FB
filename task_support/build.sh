#!/bin/bash
set -euo pipefail
arch=()
case "$(uname -m)" in arm64|aarch64) arch=(-DXVC_TARGET_ARCH=arm64);; esac
cmake -S . -B .task-build/cmake -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_TESTS=OFF -DBUILD_APPS=OFF -DENABLE_ASSEMBLY=OFF "${arch[@]}"
cmake --build .task-build/cmake -j 4
c++ -std=c++11 -I src task_support/smoke.cc .task-build/cmake/src/libxvcenc.a .task-build/cmake/src/libxvcdec.a -pthread -o .task-build/smoke
