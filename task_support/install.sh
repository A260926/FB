#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .task-build/ffi
if [ ! -f .task-build/ffi/Makefile ]; then
 (cd .task-build/ffi && ../../configure --disable-shared --disable-docs --disable-maintainer-mode --disable-dependency-tracking --disable-multi-os-directory)
fi
make -C .task-build/ffi -j2
