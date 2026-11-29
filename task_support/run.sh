#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/video-vidstab.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
cmake -S . -B "$build" -DBUILD_SHARED_LIBS=OFF -DUSE_OMP=OFF -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON
cmake --build "$build" --target vidstab --parallel 2
"${CC:-cc}" -std=c99 -DVIDSTAB_STATIC_DEFINE -Isrc -I"$build" task_support/baseline.c "$build/libvidstab.a" -lm -o "$build/baseline"
"$build/baseline"
