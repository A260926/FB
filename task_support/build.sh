#!/bin/bash
set -euo pipefail
mkdir -p .task-build/objects
cxx=${CXX:-c++}
objects=()
while IFS= read -r f; do
 obj=".task-build/objects/${f//\//_}.o"
 if [[ ! -f $obj || $f -nt $obj || task_support/build.sh -nt $obj ]] || find src/zimg graphengine/include graphengine/graphengine \( -name '*.h' -o -name '*.hpp' \) -newer "$obj" -print -quit 2>/dev/null | read -r _; then
   "$cxx" -std=c++17 -O1 -Isrc -Isrc/zimg -Igraphengine/include -DGRAPHENGINE_IMPL_NAMESPACE=zimg -DZIMG_GRAPHENGINE_API -c "$f" -o "$obj"
 fi
 objects+=("$obj")
done < <(find src/zimg graphengine/graphengine -name '*.cpp' -type f | LC_ALL=C sort | awk '$0 !~ /\/(x86|arm)\//')
ar rcs .task-build/libzimg.a "${objects[@]}"
"$cxx" -std=c++17 -O1 -Isrc/zimg/api task_support/baseline.cpp .task-build/libzimg.a -o .task-build/baseline
