#!/bin/bash
set -euo pipefail
mkdir -p .task-build/obj
rm -f .task-build/obj/*.o .task-build/libtta.a
for f in *.c; do
 cc -std=gnu11 -O2 -fwrapv -w -I. -c "$f" -o ".task-build/obj/$(basename "$f").o"
done
ar rcs .task-build/libtta.a .task-build/obj/*.o
cc -std=gnu11 -O2 -fwrapv -I. -Itask_support task_support/fixture.c task_support/baseline.c .task-build/libtta.a -o .task-build/baseline
