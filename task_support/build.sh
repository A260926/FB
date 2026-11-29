#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .task-build/objects
find src -name '*.cpp' ! -name main.cpp | LC_ALL=C sort > .task-build/sources.txt
: > .task-build/objects.txt
while IFS= read -r task_src; do
 task_obj=.task-build/objects/$(printf '%s' "$task_src" | tr / _).o
 if [ ! -f "$task_obj" ] || [ -n "$(find src -type f -newer "$task_obj" -print -quit)" ]; then
  "${CXX:-c++}" -std=c++17 -w -O0 -Isrc -I. -c "$task_src" -o "$task_obj"
 fi
 printf '%s\n' "$task_obj" >> .task-build/objects.txt
done < .task-build/sources.txt
rm -f .task-build/libraytracer.a
ar rcs .task-build/libraytracer.a $(cat .task-build/objects.txt)
"${CXX:-c++}" -std=c++17 -w -Isrc -I. checks/baseline.cpp .task-build/libraytracer.a -o .task-build/baseline
