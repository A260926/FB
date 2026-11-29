#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
compiler=${CXX:-c++}
flags=(-std=c++23 -O1 -g0 -DNDEBUG -I. -ffunction-sections -fdata-sections)
units=(Mesh GMesh MeshOp Geometry GeomOp Polygon Hh Hh_init FileIO Stat Timer Random A3dStream Ply)
if [[ $(uname -s) == Darwin ]]; then linker=(-Wl,-dead_strip); else linker=(-Wl,--gc-sections -pthread); fi
for unit in "${units[@]}"; do
 if [[ ! -f .task-build/$unit.o || libHh/$unit.cpp -nt .task-build/$unit.o ]] || find libHh -name '*.h' -newer ".task-build/$unit.o" -print -quit | read -r _; then
  "$compiler" "${flags[@]}" -c "libHh/$unit.cpp" -o ".task-build/$unit.o"
 fi
done
objects=();for unit in "${units[@]}";do objects+=(".task-build/$unit.o");done
"$compiler" "${flags[@]}" task_support/baseline.cpp "${objects[@]}" "${linker[@]}" -o .task-build/baseline
printf 'BUILD_CPU_CORE_OK units=%s\n' "${#units[@]}"
