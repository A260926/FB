#!/bin/bash
set -euo pipefail
mkdir -p .task-build
archflags=()
if [[ $(uname -s) == Darwin && $(uname -m) == arm64 ]]; then archflags=(-arch x86_64); fi
compiler=${CXX:-c++}
common=(-std=c++17 -O2 -pthread -include stddef.h -I. "${archflags[@]}")
# This upstream library contains x86 SIMD; build each ISA with its original flags.
"$compiler" "${common[@]}" -msse4.1 -c MaskedOcclusionCulling.cpp -o .task-build/moc.o
"$compiler" "${common[@]}" -msse4.1 -mavx2 -mfma -c MaskedOcclusionCullingAVX2.cpp -o .task-build/avx2.o
"$compiler" "${common[@]}" -msse4.1 -mavx2 -mfma -c MaskedOcclusionCullingAVX512.cpp -o .task-build/avx512.o
"$compiler" "${common[@]}" -c CullingThreadpool.cpp -o .task-build/pool.o
libobjs=(.task-build/moc.o .task-build/avx2.o .task-build/avx512.o .task-build/pool.o)
for source in src/*.cpp; do
  [[ -f "$source" ]] || continue
  object=".task-build/extra_$(basename "$source" .cpp).o"
  "$compiler" "${common[@]}" -c "$source" -o "$object"
  libobjs+=("$object")
done
"$compiler" "${common[@]}" task_support/baseline.cpp "${libobjs[@]}" -o .task-build/baseline
