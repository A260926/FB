#!/bin/sh
set -eu
mkdir -p .task-build
cc -std=c99 -O2 -I. $(cat task_support/sources.list) task_support/baseline.c -o .task-build/baseline
cc -std=c99 -O2 -I. $(cat task_support/sources.list) ibxm-ac/xm2wav.c -o .task-build/xm2wav
