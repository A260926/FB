#!/bin/sh
set -eu
mkdir -p .task-build
cc=${CC:-cc}
for src in src/core/*.c src/core/ipv4/*.c src/core/ipv6/*.c; do
 obj=.task-build/$(basename "$src" .c).o
 "$cc" -std=c99 -O1 -g -Wall -Wextra -I task_support/include -I src/include -c "$src" -o "$obj"
done
"$cc" -std=c99 -O1 -g -I task_support/include -I src/include -c task_support/platform.c -o .task-build/platform.o
ar rcs .task-build/liblwip.a .task-build/*.o
"$cc" -std=c99 -O1 -g -I task_support/include -I src/include task_support/baseline.c .task-build/liblwip.a -o .task-build/baseline
