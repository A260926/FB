#!/bin/bash
set -euo pipefail
compiler=${CXX:-c++}
flags=(-std=c++23 -O1 -g0 -DNDEBUG -I. -ffunction-sections -fdata-sections)
if [[ $(uname -s) == Darwin ]];then linker=(-Wl,-dead_strip);else linker=(-Wl,--gc-sections -pthread);fi
for source in libHh/*.cpp;do
 unit=${source##*/};unit=${unit%.cpp}
 if [[ ! -f .task-build/$unit.o || $source -nt .task-build/$unit.o ]] || find libHh -name '*.h' -newer ".task-build/$unit.o" -print -quit | read -r _;then
  "$compiler" "${flags[@]}" -c "$source" -o ".task-build/$unit.o"
 fi
done
objects=();for source in libHh/*.cpp;do unit=${source##*/};objects+=(".task-build/${unit%.cpp}.o");done
"$compiler" "${flags[@]}" -x c++ task_support/driver.c -x none test/CirclePacking_task_test.cpp "${objects[@]}" "${linker[@]}" -o .task-build/target
