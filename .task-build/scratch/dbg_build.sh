#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
objects=$(find enc common -name '*.o' ! -name mainenc.o -print)
cc -std=c99 -O1 -D_POSIX_C_SOURCE=200809L -I . -I common .task-build/scratch/dbg.c $objects -lm -o .task-build/scratch/dbg
D=$(ls -d "$TMPDIR"/stream_input_cases_* 2>/dev/null | tail -1)
echo "DIR=$D"
.task-build/scratch/dbg "$D/si_raw5.yuv"
