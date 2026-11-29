#!/bin/bash
set -euo pipefail
mkdir -p .task-build/obj
rm -f .task-build/obj/*.o .task-build/libalac.a
for f in codec/*.c codec/*.cpp; do
  c++ -x c++ -std=c++11 -O2 -w -DTARGET_RT_LITTLE_ENDIAN=1 -I. -Icodec -c "$f" -o ".task-build/obj/$(basename "$f").o"
done
ar rcs .task-build/libalac.a .task-build/obj/*.o
c++ -std=c++11 -O2 -I. -Icodec task_support/baseline.cpp .task-build/libalac.a -o .task-build/baseline
