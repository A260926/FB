#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .task-build
for src in aacenc/basic_op/*.c aacenc/src/*.c common/cmnMemory.c; do
 obj=.task-build/$(basename "$src" .c).o
 if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] || find aacenc/inc aacenc/basic_op common/include -name '*.h' -newer "$obj" | read -r newer; then
  cc -std=c99 -O1 -fwrapv -D__unused= -Iaacenc/inc -Iaacenc/basic_op -Icommon/include -c "$src" -o "$obj"
 fi
done
ar rcs .task-build/libvoaac.a .task-build/*.o
cc -std=c99 -O1 -Icommon/include task_support/baseline.c .task-build/libvoaac.a -o .task-build/baseline
