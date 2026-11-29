#!/bin/bash
set -euo pipefail
mkdir -p .task-build
objects=()
for source in lib/*.c; do
 case "$source" in lib/tre-match-approx.c|lib/tre-filter.c|lib/xmalloc.c) continue;; esac
 obj=.task-build/$(basename "${source%.c}").o
 cc -std=c99 -O2 -UNDEBUG -DHAVE_CONFIG_H -Itask_support -Iinclude -Ilib -c "$source" -o "$obj"
 objects+=("$obj")
done
rm -f .task-build/libtre.a
ar rcs .task-build/libtre.a "${objects[@]}"
cc -std=c99 -UNDEBUG -Iinclude task_support/baseline.c .task-build/libtre.a -o .task-build/baseline
