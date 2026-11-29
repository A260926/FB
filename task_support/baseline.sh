#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/build.sh
cc -std=c99 -O1 -Isrc/y262 task_support/encode_probe.c .task-build/core/*.o -lm -pthread -o .task-build/gop-probe
.task-build/gop-probe
echo N3026_BASELINE_OK
