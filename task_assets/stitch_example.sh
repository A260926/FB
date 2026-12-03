#!/bin/sh
# Runnable --stitch example.
#
# Joins the two bundled 32x32 AVC segments listed in inputs.tsv into a single
# FLV file with one merged AVCDecoderConfigurationRecord. Each segment lasts
# 400 ms, so the result is an 800 ms, eight-frame video: four red frames
# followed by four blue frames.
#
# Run from the repository root:
#   sh task_assets/stitch_example.sh
set -e

FLVMETA=${FLVMETA:-./build/src/flvmeta}
if [ ! -x "$FLVMETA" ]; then
    # fall back to the CMake build tree used by the task harness
    FLVMETA=./.task-build/cmake/src/flvmeta
fi

OUT=${1:-./stitched.flv}

"$FLVMETA" --stitch task_assets/inputs.tsv "$OUT"
echo "wrote $OUT"
