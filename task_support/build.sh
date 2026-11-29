#!/bin/bash
set -euo pipefail
mkdir -p .task-build
rm -f .task-build/*.o .task-build/libplayer.a
for source_file in $(find . -maxdepth 1 -name '*.c' | sort); do
 object_file=.task-build/$(basename "$source_file" .c).o
 cc -std=c99 -O2 -I. -c "$source_file" -o "$object_file"
done
ar rcs .task-build/libplayer.a .task-build/*.o
cc -std=c99 -O2 -I. task_support/baseline.c .task-build/libplayer.a -lm -o .task-build/baseline
