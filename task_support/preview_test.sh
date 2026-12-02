#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
cc -std=c99 -Wall -Wextra -O2 -I. -c smacker.c -o .task-build/smacker.o
c++ -std=c++11 -Wall -Wextra -O2 -I. task_support/preview_test.cpp .task-build/smacker.o -o .task-build/smk-preview-test
.task-build/smk-preview-test
echo N3037_PREVIEW_OK
