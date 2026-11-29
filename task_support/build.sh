#!/bin/bash
set -euo pipefail
mkdir -p .task-build/enc .task-build/dec .task-build/common build
for dir in common enc dec; do
 for src in "$dir"/*.c; do
  [[ "$src" == *_gen.c ]] && continue
  obj=.task-build/${src%.c}.o
  cc -std=c99 -O1 -fcommon -I common -I enc -I dec -c "$src" -o "$obj"
 done
done
cc -o .task-build/Thorenc .task-build/enc/*.o .task-build/common/*.o -lm
cc -o .task-build/Thordec .task-build/dec/*.o .task-build/common/*.o -lm
cc -std=c99 -O1 task_support/baseline.c -o .task-build/baseline
