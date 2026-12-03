#!/bin/sh
set -eu
# Builds the static library and the standalone straight-alpha RGBA checker
# (task_support/straight_alpha_check.c) in a throwaway directory, then runs it.
build=$(mktemp -d "${TMPDIR:-/tmp}/video-vidstab-alpha.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
cmake -S . -B "$build" -DBUILD_SHARED_LIBS=OFF -DUSE_OMP=OFF -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON
cmake --build "$build" --target vidstab --parallel 2
"${CC:-cc}" -std=c99 -DVIDSTAB_STATIC_DEFINE -Isrc -I"$build" \
  task_support/straight_alpha_check.c "$build/libvidstab.a" -lm \
  -o "$build/straight_alpha_check"
"$build/straight_alpha_check"
