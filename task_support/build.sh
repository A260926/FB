#!/bin/bash
set -euo pipefail
mkdir -p .task-build
# Direct compilation deliberately replaces all output objects each invocation.
flags=(-std=c++17 -O1 -pthread -Isrc -Ithird_party/glm -Ithird_party/stb/include -Ithird_party/md5 -I. -include cstring -include cfloat)
if [[ $(uname -m) == arm64 || $(uname -m) == aarch64 ]]; then flags+=(-DGLM_FORCE_NEON); else flags+=(-mavx2); fi
sources=(src/Render/Software/RendererSoft.cpp src/Base/Geometry.cpp src/Base/Logger.cpp src/Base/ImageUtils.cpp)
if [[ $1 == target ]]; then
 test -s src/Render/Software/DistortionSoft.h
 test -s src/Render/Software/DistortionSoft.cpp
 while IFS= read -r source; do
  if [[ $source != src/Render/Software/RendererSoft.cpp ]]; then sources+=("$source"); fi
 done < <(find src/Render/Software -name '*.cpp' -type f | sort)
 flags+=(-include src/Render/Software/DistortionSoft.h)
fi
cc -O1 -Ithird_party/md5 -c third_party/md5/md5.c -o .task-build/md5.o
# Compile every required production source into one relocatable archive input set.
objects=()
for source in "${sources[@]}"; do
 object=".task-build/$(echo "$source" | tr '/.' '__').o"
 c++ "${flags[@]}" -c "$source" -o "$object"
 objects+=("$object")
done
rm -f .task-build/production.a
ar rcs .task-build/production.a "${objects[@]}" .task-build/md5.o
c++ "${flags[@]}" checks/baseline.cpp .task-build/production.a -o .task-build/baseline
