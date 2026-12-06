#!/bin/bash
#
# field_test.sh - build libdv (scalar task configuration), generate the
# row-parity colour clips, build and run the field-planar test suite and
# the interactive-style C example.
#
# Exit status is non-zero if any check fails.
set -euo pipefail
cd "$(dirname "$0")/.."

CC="${CC:-cc}"
CFLAGS="-std=gnu99 -O2 -Wall -Wno-unused-result -DHAVE_CONFIG_H=1 -I.task-build -I. -Ilibdv"
BUILD=".task-build"

echo "== [1/4] building libdv.a (task scalar config)"
bash task_support/build.sh >/dev/null

echo "== [2/4] ensuring row-parity clips exist"
# The parity clips are committed under task_support/fixtures; regenerate
# them with ffmpeg when the generator is available and the clips are missing.
if [ ! -s task_support/fixtures/parity_ntsc.dv ] || [ ! -s task_support/fixtures/parity_pal.dv ]; then
    if command -v python3 >/dev/null && command -v ffmpeg >/dev/null; then
        python3 -I task_support/make_parity_clips.py
    else
        echo "ERROR: parity clips missing and python3/ffmpeg unavailable to build them" >&2
        exit 1
    fi
else
    echo "  parity clips present (task_support/fixtures/parity_*.dv)"
fi

echo "== [3/4] building and running field_test"
$CC $CFLAGS task_support/field_test.c task_support/field_ref.c \
    "$BUILD/libdv.a" -lm -pthread -o "$BUILD/field_test"
"$BUILD/field_test" | tee "$BUILD/field_test.log"

echo "== [4/4] building and running field_example"
$CC $CFLAGS task_support/field_example.c task_support/field_ref.c \
    "$BUILD/libdv.a" -lm -pthread -o "$BUILD/field_example"
"$BUILD/field_example" | tee "$BUILD/field_example.log"

echo
echo "FIELD_TEST_SCRIPT_OK"
