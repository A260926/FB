#!/bin/bash
set -euo pipefail
# The object is compiled with cc by task_support/run.sh, not supplied by analysis/*.cpp.
test -s .task-build/riscv-disas.o
rm -f .task-build/decode-api-c .task-build/decode-api-cpp
cc -std=gnu99 -Werror=implicit-function-declaration -O1 -g -I. -Isrc checks/decode_api_consumer.c .task-build/riscv-disas.o -o .task-build/decode-api-c
c++ -std=c++17 -O1 -g -I. -Isrc checks/decode_api_consumer.cpp .task-build/riscv-disas.o -o .task-build/decode-api-cpp
.task-build/decode-api-c
.task-build/decode-api-cpp
