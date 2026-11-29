#!/bin/bash
set -euo pipefail
mkdir -p .task-build
cc -std=c11 -D_M_X64 -Itask_support/compat -I. -c src/hde/hde64.c -o .task-build/hde64.o
cc -std=c11 -D_M_X64 -Itask_support/compat -I. baseline/decode.c .task-build/hde64.o -o .task-build/baseline
objects=(.task-build/hde64.o)
shopt -s nullglob
for f in analysis/*.cpp; do
 obj=.task-build/$(basename "$f" .cpp).o
 c++ -std=c++17 -Wall -Wextra -I. -Itask_support/compat -c "$f" -o "$obj"
 objects+=("$obj")
done
rm -f .task-build/libstackaudit.a
ar rcs .task-build/libstackaudit.a "${objects[@]}"
printf '\306\104\044\007\000\303' > .task-build/bad.bin
[[ $(od -An -tx1 -v .task-build/bad.bin | tr -d "[:space:]") == c644240700c3 ]]
