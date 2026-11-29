#!/bin/bash
set -euo pipefail
rm -rf .task-build/example
mkdir .task-build/example
cc -std=c99 -O1 examples/roi_demo.c -o .task-build/roi_demo
.task-build/roi_demo .task-build/example
for f in input.yuv roi.txt stream.bit encoder.yuv decoded.yuv; do test -s ".task-build/example/$f"; done
cc -std=c99 -O1 task_support/check_yuv.c -o .task-build/check_yuv
.task-build/check_yuv .task-build/example/encoder.yuv .task-build/example/decoded.yuv 122880
