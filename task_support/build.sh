#!/bin/bash
set -euo pipefail
mkdir -p .task-build/obj
for src in libtwolame/*.c; do
 obj=.task-build/obj/$(basename "${src%.c}").o
 cc -std=c99 -O1 -I task_support -I libtwolame -c "$src" -o "$obj"
done
ar rcs .task-build/libtwolame.a .task-build/obj/*.o
cc -std=c99 -O1 -I libtwolame task_support/baseline.c .task-build/libtwolame.a -lm -o .task-build/baseline
