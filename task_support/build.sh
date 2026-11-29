#!/bin/bash
set -euo pipefail
mkdir -p .task-build
objects=()
for source in codec/*.c codec/*.cpp; do
  object=".task-build/$(basename "${source%.*}").o"
  c++ -x c++ -std=c++11 -O2 -Wno-multichar -Wno-deprecated-register -Icodec -c "$source" -o "$object"
  objects+=("$object")
done
ar rcs .task-build/libalac.a "${objects[@]}"
