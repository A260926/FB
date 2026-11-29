#!/bin/bash
set -euo pipefail
mkdir -p .task-build
if [[ ! -f .task-build/Makefile ]]; then
 (cd .task-build; CFLAGS="-O1 -std=gnu99" PKG_CONFIG=false ../configure --disable-shared --enable-static --disable-openmp --disable-symlinks --enable-formats=no --without-libltdl --without-ladspa --without-magic --without-png --without-id3tag --without-libgsm >configure.log 2>&1) || { tail -30 .task-build/configure.log; exit 1; }
fi
make -C .task-build clean >.task-build/build.log 2>&1
make -C .task-build -j4 >>.task-build/build.log 2>&1 || { tail -30 .task-build/build.log; exit 1; }
