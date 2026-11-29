#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B .task-build -DCMAKE_BUILD_TYPE=Release -DOAPV_BUILD_SHARED_LIB=OFF -DOAPV_BUILD_APPS=ON -DENABLE_TESTS=OFF
cmake --build .task-build --parallel 2
platform=-DLINUX
if [[ $(uname -s) == Darwin ]]; then platform=-DMACOS; fi
cc -std=c99 -O2 -DOAPV_STATIC_DEFINE -DANY "$platform" -Iinc -Iapp task_support/baseline.c .task-build/lib/liboapv.a -lm -pthread -o .task-build/baseline
