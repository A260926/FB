#!/bin/bash
set -euo pipefail
cc -std=c11 -Werror=implicit-function-declaration -I. -Ivm -Ivm/inc task_support/api_consumer.c .task-build/libproduction.a -o .task-build/api-consumer
.task-build/api-consumer
test -s examples/checked_jit.c
rm -f .task-build/example .task-build/example.out
cc -std=c11 -Werror=implicit-function-declaration -Ivm -Ivm/inc examples/checked_jit.c .task-build/libproduction.a -o .task-build/example
.task-build/example > .task-build/example.out
cat .task-build/example.out
grep -Eq '^CHECKED_JIT_OK result=42 rejected_pc=1 preserved=42$' .task-build/example.out
