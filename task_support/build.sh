#!/bin/bash
set -euo pipefail
mkdir -p .task-build
compiler=${CC:-cc}
for src in quickjs.c quickjs-libc.c dtoa.c libregexp.c libunicode.c; do
  "$compiler" -std=c11 -D_GNU_SOURCE -DQUICKJS_NG_BUILD -g -O0 -I. -c "$src" -o ".task-build/${src%.c}.o"
done
"$compiler" -std=c11 -D_GNU_SOURCE -g -O0 -I. demo/existing.c .task-build/quickjs.o .task-build/quickjs-libc.o .task-build/dtoa.o .task-build/libregexp.o .task-build/libunicode.o -lm -lpthread -o .task-build/existing
