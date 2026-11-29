#!/bin/bash
set -euo pipefail
mkdir -p .task-build
rm -f .task-build/*.o .task-build/libudis.a .task-build/base .task-build/libcheck
for f in libudis86/*.c; do
 if [[ $f == libudis86/rtm.c && ${1:-baseline} != target ]]; then continue; fi
 cc -std=c99 -DHAVE_STRING_H=1 -DHAVE_STDINT_H=1 -I. -c "$f" -o ".task-build/$(basename "${f%.c}").o"
done
ar rcs .task-build/libudis.a .task-build/*.o
cc -std=c99 -I. task_support/baseline.c .task-build/libudis.a -o .task-build/base
cc -std=c99 -I. tests/libcheck.c .task-build/libudis.a -o .task-build/libcheck
