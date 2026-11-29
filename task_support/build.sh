#!/bin/bash
set -euo pipefail
if [[ $mode == target ]]; then
 test -s SkeletalAnimation/SkinningAdjoint.h
 test -s SkeletalAnimation/SkinningAdjoint.cpp
 test -s examples/skinning_adjoint.cpp
fi
mkdir -p .task-build
# Each compilation runs unconditionally; no timestamp-based reuse.
objects=(.task-build/SkeletalModel.o .task-build/SkeletalModelSerializer.o)
for source_file in SkeletalAnimation/*.cpp; do
 object_file=".task-build/$(basename "$source_file" .cpp).o"
 if [[ $mode == target ]]; then
  c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm -include SkeletalAnimation/SkinningAdjoint.h -c "$source_file" -o "$object_file"
 else
  c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm -c "$source_file" -o "$object_file"
 fi
 if [[ $source_file != SkeletalAnimation/SkeletalModel.cpp && $source_file != SkeletalAnimation/SkeletalModelSerializer.cpp ]]; then objects+=("$object_file"); fi
done
c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm -c task_support/driver.c -o .task-build/driver.o
c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm task_support/baseline.cpp "${objects[@]}" -o .task-build/baseline
