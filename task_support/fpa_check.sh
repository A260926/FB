#!/bin/bash
#
# fpa_check.sh - build and run the Frame Packing Arrangement (D.1.26)
# typed codec + presentation resolver self-test/demo.
#
# Mirrors task_support/baseline.sh (which stays the h264bitstream SEI
# raw-payload regression) but adds the fpa_sei / fpa_resolver modules and
# the comprehensive task_support/fpa_demo.c suite.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build

CC="${CC:-cc}"
CFLAGS="-std=c99 -O2 -DHAVE_SEI=1 -I."
WARN="-Wall -Wextra -Wshadow"

# Library objects (same source set the baseline probe links).
$CC $CFLAGS -c h264_stream.c -o .task-build/h264_stream.o
$CC $CFLAGS -c h264_sei.c    -o .task-build/h264_sei.o
$CC $CFLAGS -c h264_nal.c    -o .task-build/h264_nal.o

# New FPA modules and the demo, with extra warnings for our own code.
$CC $CFLAGS $WARN -c fpa_sei.c     -o .task-build/fpa_sei.o
$CC $CFLAGS $WARN -c fpa_resolver.c -o .task-build/fpa_resolver.o
$CC $CFLAGS $WARN -c task_support/fpa_demo.c -o .task-build/fpa_demo.o

$CC $CFLAGS .task-build/fpa_demo.o .task-build/fpa_sei.o \
    .task-build/fpa_resolver.o .task-build/h264_stream.o \
    .task-build/h264_sei.o .task-build/h264_nal.o -lm \
    -o .task-build/fpa-demo

# Real-file Annex-B walker example (build only; needs a .264 argument at run).
$CC $CFLAGS $WARN task_support/fpa_file_probe.c .task-build/fpa_sei.o \
    .task-build/h264_stream.o .task-build/h264_sei.o .task-build/h264_nal.o \
    -lm -o .task-build/fpa-file-probe

.task-build/fpa-demo 2>&1 | tee .task-build/fpa_demo.out

# Independent Python bit-packer cross-check of the locked byte vectors.
if command -v python3 >/dev/null 2>&1; then
    python3 task_support/fpa_vectors.py --check .task-build/fpa_demo.out
else
    echo "fpa_check: python3 not available; skipping independent vector cross-check"
fi

echo N3036_FPA_OK
