#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test -s app/oapv_app_crop.c
test -s task_support/normal.pbu
cmake --build .task-build --target oapv_app_crop --parallel 2
rm -f .task-build/crop.pbu
.task-build/bin/oapv_app_crop task_support/normal.pbu .task-build/crop.pbu 16 16 64 32 32 16 12 12 12
test -s .task-build/crop.pbu
platform=-DLINUX
if [[ $(uname -s) == Darwin ]]; then platform=-DMACOS; fi
cc -std=c99 -O2 -DOAPV_STATIC_DEFINE -DANY "$platform" -Iinc -Iapp task_support/check-demo.c .task-build/lib/liboapv.a -lm -pthread -o .task-build/check-demo
.task-build/check-demo
