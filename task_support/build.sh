#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B .task-build/cmake -DCMAKE_BUILD_TYPE=Debug -DBUILD_GUI=OFF -DBUILD_TESTING=OFF -DHAVE_RULES=OFF -DUSE_MATCHCOMPILER=Off -DDISABLE_DMAKE=ON -DCMAKE_DISABLE_FIND_PACKAGE_Python=TRUE -DUSE_BUNDLED_TINYXML2=ON
cmake --build .task-build/cmake --target cppcheck -j2
