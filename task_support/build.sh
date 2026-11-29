#!/bin/bash
set -euo pipefail
mkdir -p .task-build
cc -std=c11 -O2 -Wall -Wextra -I. -c aes.c -o .task-build/aes.o
cc -std=c11 -O2 -I. baseline/normal.c .task-build/aes.o -o .task-build/baseline
cc -std=c11 -O2 -I. baseline/share_domain.c -o .task-build/share_domain
cc -std=c11 -O2 -I. test.c .task-build/aes.o -o .task-build/upstream_tests
objects=(.task-build/aes.o)
trace_objects=(.task-build/aes.o)
shopt -s nullglob
for f in masked/*.c; do
 obj=.task-build/$(basename "$f" .c).o
 cc -std=c11 -O2 -Wall -Wextra -I. -c "$f" -o "$obj"
 objects+=("$obj")
 trace_obj=.task-build/$(basename "$f" .c).trace.o
 cc -std=c11 -O2 -Wall -Wextra -DAES_MASKED_TRACE -I. -c "$f" -o "$trace_obj"
 trace_objects+=("$trace_obj")
done
rm -f .task-build/libtiny_masked.a
ar rcs .task-build/libtiny_masked.a "${objects[@]}"
rm -f .task-build/libtiny_masked_trace.a
ar rcs .task-build/libtiny_masked_trace.a "${trace_objects[@]}"
