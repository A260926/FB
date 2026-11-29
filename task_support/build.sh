#!/bin/bash
set -euo pipefail
mkdir -p .task-build
flags=(-std=c++17 -O1 -ffunction-sections -fdata-sections -Ilibs -Iexts/stb_image -I.)
for unit in bvh scene shape trace image; do
  src="libs/yocto/yocto_${unit}.cpp"
  obj=".task-build/yocto_${unit}.o"
  # Recompile this source or shared header dependencies when they change.
  if [[ ! -f "$obj" ]] || [[ "$src" -nt "$obj" ]] || [[ -n "$(find libs/yocto exts/stb_image -type f -name '*.h' -newer "$obj" -print -quit)" ]]; then
    c++ "${flags[@]}" -c "$src" -o "$obj"
  fi
done
ar rcs .task-build/libcpu.a .task-build/yocto_{bvh,scene,shape,trace,image}.o
