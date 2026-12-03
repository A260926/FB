#!/bin/sh
#
# Example: stitch two same-specification AVC FLV segments into one file.
#
# The manifest lists one segment per line as "PATH<TAB>DURATION_MS".
# task_assets/inputs.tsv describes the two 400ms red and blue sample
# segments shipped with the project.
#
# Run this script from the repository root after building flvmeta, e.g.:
#
#     cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
#     cmake --build build
#     sh examples/stitch.sh
#
set -e
FLVMETA=${FLVMETA:-.task-build/cmake/src/flvmeta}
"$FLVMETA" --stitch task_assets/inputs.tsv .task-build/example-stitched.flv
"$FLVMETA" --full-dump .task-build/example-stitched.flv
