#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .task-build/objects
case $(uname -s) in Darwin) task_os=Mac; task_platform_flags=;; Linux) task_os=Linux; task_platform_flags=-Dlinux;; *) exit 2;; esac
find hlslang/GLSLCodeGen hlslang/MachineIndependent -name '*.cpp' | LC_ALL=C sort > .task-build/sources.txt
printf '%s\n' "hlslang/OSDependent/$task_os/ossource.cpp" >> .task-build/sources.txt
: > .task-build/objects.txt
while IFS= read -r task_src; do
 task_obj=.task-build/objects/$(printf '%s' "$task_src" | tr / _).o
 # Rebuild for header changes too; normal repeated runs can reuse the complete archive.
 if [ ! -f "$task_obj" ] || [ -n "$(find hlslang include -type f -newer "$task_obj" -print -quit)" ]; then
  "${CXX:-c++}" -std=c++14 -w -O0 $task_platform_flags -Iinclude -Ihlslang -Ihlslang/MachineIndependent -Ihlslang/OSDependent/"$task_os" -c "$task_src" -o "$task_obj"
 fi
 printf '%s\n' "$task_obj" >> .task-build/objects.txt
done < .task-build/sources.txt
rm -f .task-build/libhlsl.a
ar rcs .task-build/libhlsl.a $(cat .task-build/objects.txt)
"${CXX:-c++}" -std=c++14 -w -O0 -I. -Iinclude checks/baseline.cpp .task-build/libhlsl.a -pthread -o .task-build/baseline
