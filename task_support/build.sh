#!/bin/sh
set -eu
mkdir -p .task-build
cmake -S . -B .task-build/cmake -DUSE_MPEG=OFF -DUSE_VORBIS=OFF -DUSE_FFMPEG=OFF -DUSE_G7221=OFF -DUSE_G719=OFF -DUSE_ATRAC9=OFF -DUSE_CELT=OFF -DUSE_SPEEX=OFF -DBUILD_CLI=OFF -DBUILD_V123=OFF -DBUILD_AUDACIOUS=OFF -DBUILD_SHARED_LIBS=OFF
cmake --build .task-build/cmake --target libvgmstream -j 4
cc -std=c11 -O2 -I. -Iext_includes task_support/baseline.c .task-build/cmake/src/libvgmstream.a -lm -o .task-build/baseline
