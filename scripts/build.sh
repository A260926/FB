#!/bin/bash
set -euo pipefail
cmake -S . -B .task-build/build -DCMAKE_BUILD_TYPE=Debug
cmake --build .task-build/build --parallel 4
