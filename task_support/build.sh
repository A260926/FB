#!/bin/bash
set -euo pipefail
rm -rf .task-build
mkdir .task-build
for source_file in libudis86/*.c; do
  cc -std=c99 -O2 -DHAVE_STRING_H -I. -Ilibudis86 -c "$source_file" -o ".task-build/$(basename "${source_file%.c}").o"
done
ar rcs .task-build/libudis86.a .task-build/*.o
cc -std=c99 -O2 -DHAVE_STRING_H -I. tests/libcheck.c .task-build/libudis86.a -o .task-build/libcheck
cc -std=c99 -O2 -DHAVE_STRING_H -I. task_support/baseline.c .task-build/libudis86.a -o .task-build/baseline
