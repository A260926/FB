#!/bin/bash
set -euo pipefail
mkdir -p .task-build/obj
rm -f .task-build/obj/*.o .task-build/libproduction.a
extra=()
if [[ $(uname -s) == Darwin ]]; then extra=(-Ivm/compat/macos); fi
for src in vm/*.c; do
 cc -std=c11 -O1 -fno-strict-aliasing -Ivm -Ivm/inc "${extra[@]}" -c "$src" -o .task-build/obj/$(basename "${src%.c}").o
done
ar rcs .task-build/libproduction.a .task-build/obj/*.o
cc -std=c11 -Ivm -Ivm/inc task_support/baseline.c .task-build/libproduction.a -o .task-build/baseline
