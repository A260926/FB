#!/bin/sh
set -eu
bash task_support/install.sh
${CC:-cc} -std=c11 -O1 -g -I .task-build/ffi/include task_support/baseline.c .task-build/ffi/.libs/libffi.a -o .task-build/baseline
# Run one unchanged upstream aggregate regression as a second control.
${CC:-cc} -std=c11 -O1 -g -I .task-build/ffi/include -I .task-build/ffi -I testsuite/libffi.call testsuite/libffi.closures/nested_struct13.c .task-build/ffi/.libs/libffi.a -o .task-build/upstream-nested
