#!/bin/bash
set -euo pipefail
rm -rf .task-build
mkdir .task-build
flags=(-std=c99 -O2 -Iinclude -Isrc -DHAVE_STDBOOL_H=1 -DHAVE_LRINT=1 -DHAVE_LRINTF=1 -DENABLE_SINC_FAST_CONVERTER -DENABLE_SINC_MEDIUM_CONVERTER -DENABLE_SINC_BEST_CONVERTER '-DPACKAGE="libsamplerate"' '-DVERSION="0.2.2"')
for source in src/*.c; do
  object=.task-build/$(basename "${source%.c}").o
  cc "${flags[@]}" -c "$source" -o "$object"
done
ar rcs .task-build/libsamplerate.a .task-build/*.o
cc -std=c99 -O2 -Iinclude task_support/baseline.c .task-build/libsamplerate.a -lm -o .task-build/baseline
