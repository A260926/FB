#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/build.sh
cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv task_support/raster.c .task-build/libdv.a -lm -pthread -o .task-build/raster
.task-build/raster
cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv task_support/fields_test.c .task-build/libdv.a -lm -pthread -o .task-build/fields_test
.task-build/fields_test
cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv task_support/fields_example.c .task-build/libdv.a -lm -pthread -o .task-build/fields_example
.task-build/fields_example task_support/fixtures/ntsc.dv
.task-build/fields_example task_support/fixtures/pal.dv
echo N3030_BASELINE_OK
