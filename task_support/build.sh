#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
archflags=(); if [[ $(uname -s) == Darwin && $(uname -m) == arm64 ]]; then archflags=(-arch x86_64); fi
cxx=${CXX:-c++}
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. -msse4.1 -c MaskedOcclusionCulling.cpp -o .task-build/moc.o
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. -mavx2 -mfma -msse4.1 -c MaskedOcclusionCullingAVX2.cpp -o .task-build/avx2.o
"$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -I. -c MaskedOcclusionCullingAVX512.cpp -o .task-build/avx512.o
objs=(.task-build/moc.o .task-build/avx2.o .task-build/avx512.o)
for src in src/*.cpp; do
 if [[ -f "$src" ]]; then out=".task-build/$(basename "$src").o"; "$cxx" "${archflags[@]}" -std=c++17 -O1 -pthread -msse4.1 -I. -c "$src" -o "$out"; objs+=("$out"); fi
done
