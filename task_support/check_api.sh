#!/bin/sh
set -eu
cc -O2 -std=c99 -Iinclude task_support/api_smoke.c .task-build/libmpeg2.a -o .task-build/api_smoke
.task-build/api_smoke
test -s examples/ivtc_demo.c
cc -O2 -std=c99 -Iinclude examples/ivtc_demo.c .task-build/libmpeg2.a -o .task-build/ivtc_demo
cc -O2 -std=c99 task_support/validate_demo.c -o .task-build/validate_demo
for name in a b; do
  prefix=".task-build/demo-$name"
  rm -f "$prefix.yuv" "$prefix.csv"
  .task-build/ivtc_demo "fixtures/witness-$name.m2v" "$prefix"
  test -s "$prefix.yuv"
  test -s "$prefix.csv"
  .task-build/validate_demo "$prefix" "$name"
done
