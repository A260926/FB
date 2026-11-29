#!/bin/sh
set -eu
test -s testsuite/abi-fuzz/main.c
cli_objects=""
helper_objects=""
for src in testsuite/abi-fuzz/*.c; do
 [ "$src" != testsuite/abi-fuzz/contract.c ] || continue
 obj=.task-build/abi-$(basename "$src" .c).o
 ${CC:-cc} -std=c11 -O1 -g -I. -I .task-build/ffi/include -c "$src" -o "$obj"
 cli_objects="$cli_objects $obj"
 [ "$src" = testsuite/abi-fuzz/main.c ] || helper_objects="$helper_objects $obj"
done
${CC:-cc} $cli_objects .task-build/ffi/.libs/libffi.a -o .task-build/abi-fuzz
${CC:-cc} -std=c11 -O1 -g -I. -I .task-build/ffi/include task_support/driver.c testsuite/abi-fuzz/contract.c $helper_objects .task-build/ffi/.libs/libffi.a -o .task-build/target
