#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/build.sh baseline
cc -std=c99 task_support/make_input.c -o .task-build/make-input
.task-build/make-input .task-build/source.yuv
for depth in 8 10; do
  .task-build/Thorenc -if .task-build/source.yuv -of ".task-build/$depth.bit" -rf ".task-build/$depth.rec.yuv" -width 64 -height 64 -n 5 -qp 32 -num_reorder_pics 0 -encoder_speed 2 -cdef 0 -clpf 1 -bitdepth "$depth" > ".task-build/$depth.encode.log" 2>&1
  .task-build/Thordec ".task-build/$depth.bit" ".task-build/$depth.dec.yuv" > ".task-build/$depth.decode.log" 2>&1
  cmp ".task-build/$depth.rec.yuv" ".task-build/$depth.dec.yuv"
  test "$(wc -c < ".task-build/$depth.dec.yuv" | tr -d ' ')" = 30720
  printf 'THOR_CLPF_BASELINE bitdepth=%s frames=5 bytes=30720\n' "$depth"
done
echo N3027_BASELINE_OK
