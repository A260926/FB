#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
build_dir=.task-build/current
mkdir -p "$build_dir"
rm -f "$build_dir"/*.o "$build_dir/production.a"
while IFS= read -r src; do
  case "$src" in
    source/main.cpp|source/octree/*.cpp|source/bvh/bvh.cpp|source/integrator/photon-mapper/photon-mapper.cpp) continue ;;
  esac
  printf '#include "%s"\n' "$src"
done < <(find source -name '*.cpp' -type f | sort) > "$build_dir/production.cpp"
flags=(-std=c++20 -O1 -pthread -I. -Ilib/glm -Ilib/nlohmann -Wno-deprecated-literal-operator -Wno-comment)
c++ "${flags[@]}" -c "$build_dir/production.cpp" -o "$build_dir/unity.o"
c++ "${flags[@]}" -c source/bvh/bvh.cpp -o "$build_dir/bvh.o"
c++ "${flags[@]}" -c source/integrator/photon-mapper/photon-mapper.cpp -o "$build_dir/photon.o"
ar rcs "$build_dir/production.a" "$build_dir/unity.o" "$build_dir/bvh.o" "$build_dir/photon.o"
