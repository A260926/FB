#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
objects=$(find enc common -name '*.o' ! -name mainenc.o -print)
cc -std=c99 -O1 -D_POSIX_C_SOURCE=200809L -I . -I common task_support/driver.c tests/stream_input_cases.c $objects -lm -o .task-build/target
echo "TEST BUILD OK"
.task-build/target
