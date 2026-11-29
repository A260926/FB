#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
cc -std=c99 -O2 -DHAVE_SEI=1 -I. task_support/sei_probe.c h264_stream.c h264_sei.c h264_nal.c -lm -o .task-build/sei-probe
.task-build/sei-probe
echo N3036_BASELINE_OK
