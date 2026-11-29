#!/bin/bash
set -euo pipefail
rm -f .task-build/example.mp2
cc -std=c99 -O1 -I libtwolame examples/noise_shaping.c .task-build/libtwolame.a -lm -o .task-build/noise_shaping
.task-build/noise_shaping .task-build/example.mp2
cc -std=c99 -O1 task_support/check_mp2.c -o .task-build/check_mp2
.task-build/check_mp2 .task-build/example.mp2
