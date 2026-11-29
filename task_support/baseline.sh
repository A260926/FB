#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/build.sh
cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv task_support/raster.c .task-build/libdv.a -lm -pthread -o .task-build/raster
.task-build/raster
echo N3030_BASELINE_OK
