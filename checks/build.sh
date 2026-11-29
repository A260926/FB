#!/bin/sh
set -eu
mkdir -p .task-build
for source in src/*.c; do
 cc -std=c99 -O2 -Isrc -c "$source" -o ".task-build/$(basename "$source" .c).o"
done
ar rcs .task-build/libcmixer.a .task-build/*.o
cc -std=c99 -O2 -Isrc checks/baseline.c .task-build/libcmixer.a -lm -o .task-build/baseline
