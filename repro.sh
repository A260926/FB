#!/bin/bash
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cmake -S . -B "$work/build" -DBUILD_SHARED_LIBS=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/build" --parallel 2
c++ -std=c++17 -O2 -Isrc/LercLib/include preview.cpp "$work/build/libLerc.a" -o "$work/demo"
if [[ "$(uname -s)" == Darwin ]]; then
  /usr/bin/time -l "$work/demo"
else
  "$work/demo"
fi
