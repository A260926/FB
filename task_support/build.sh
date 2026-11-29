#!/bin/bash
set -euo pipefail
mkdir -p .task-build
cmake -S . -B .task-build/zydis -DCMAKE_BUILD_TYPE=Release -DZYDIS_BUILD_EXAMPLES=OFF -DZYDIS_BUILD_TOOLS=OFF -DZYDIS_BUILD_TESTS=OFF -DZYDIS_BUILD_DOXYGEN=OFF -DZYCORE_BUILD_TESTS=OFF -DZYAN_SYSTEM_ZYCORE=OFF
cmake --build .task-build/zydis -j2
cc -std=c99 -UNDEBUG -DZYDIS_STATIC_BUILD -DZYCORE_STATIC_BUILD -Iinclude -Idependencies/zycore/include -I.task-build/zydis task_support/baseline.c .task-build/zydis/libZydis.a .task-build/zydis/zycore/libZycore.a -lpthread -o .task-build/baseline
