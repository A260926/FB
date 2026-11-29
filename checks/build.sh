#!/bin/sh
set -eu
mkdir -p .task-build
cc -std=c99 -O2 -Wno-unknown-pragmas -DUSE_DEFAULT_STDLIB -DHELIX_LOGGING_ACTIVE=0 -Isrc -Isrc/libhelix-aac -c checks/allocator.c -o .task-build/allocator.o
for source in src/libhelix-aac/*.c; do
 cc -std=c99 -O2 -Wno-unknown-pragmas -DUSE_DEFAULT_STDLIB -DHELIX_LOGGING_ACTIVE=0 -Isrc -Isrc/libhelix-aac -c "$source" -o ".task-build/$(basename "$source" .c).o"
done
ar rcs .task-build/libaac.a .task-build/*.o
cc -std=c99 -O2 -Isrc/libhelix-aac checks/baseline.c .task-build/libaac.a -lm -o .task-build/baseline
