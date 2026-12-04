#!/bin/bash
# Field-planar decode test: builds the scalar library, regenerates the
# row-parity DV clips, then runs both the original full-frame raster
# baseline and the full-frame/field-planar cross-check example.
set -euo pipefail
cd "$(dirname "$0")/.."

bash task_support/build.sh

cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv \
	task_support/gen_parity.c .task-build/libdv.a -lm -pthread \
	-o .task-build/gen_parity
./.task-build/gen_parity 0 task_support/fixtures/parity_ntsc.dv
./.task-build/gen_parity 1 task_support/fixtures/parity_pal.dv

cc -std=gnu99 -O2 -I. -I.task-build -Ilibdv \
	task_support/field_example.c .task-build/libdv.a -lm -pthread \
	-o .task-build/field_example
./.task-build/field_example

bash task_support/baseline.sh >/dev/null
echo N3030_FIELD_TEST_OK
