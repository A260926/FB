#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/test_editable_csg.cpp; fi
mkdir -p .task-build
flags=(-std=c++17 -O0 -pthread -I. -Iinclude -I.task-build/native/include)
extra_flags=""
if [[ $mode == target ]]; then
  test -s include/manifold/editable_csg.h
  test -s src/editable_csg.cpp
  extra_flags="-std=c++17 -I$PWD/include -include $PWD/include/manifold/editable_csg.h"
  flags+=(-include manifold/editable_csg.h)
fi
cmake -S . -B .task-build/native -DBUILD_SHARED_LIBS=OFF -DMANIFOLD_TEST=OFF -DMANIFOLD_CBIND=OFF -DMANIFOLD_PYBIND=OFF -DMANIFOLD_PAR=OFF -DMANIFOLD_DOWNLOADS=OFF -DTRACY_ENABLE=OFF -DASSIMP_ENABLE=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS_DEBUG="-O0 -g0" -DCMAKE_CXX_FLAGS="$extra_flags" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build .task-build/native --target manifold --clean-first -j 6
lib=.task-build/native/src/libmanifold.a
test -s "$lib"
if [[ $mode == target ]]; then
  grep -F '"file":' .task-build/native/compile_commands.json | grep -F "$PWD/src/editable_csg.cpp" >/dev/null
fi
c++ "${flags[@]}" task_support/baseline.cpp "$lib" -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ "${flags[@]}" task_support/api_consumer.cpp "$lib" -o .task-build/api-consumer
.task-build/api-consumer
test -s examples/editable_csg.cpp
c++ "${flags[@]}" examples/editable_csg.cpp "$lib" -o .task-build/example
example_dir=$(mktemp -d .task-build/example.XXXXXX)
.task-build/example "$example_dir/edited.obj"
test -s "$example_dir/edited.obj"
grep -q '^f ' "$example_dir/edited.obj"
grep -q '^v ' "$example_dir/edited.obj"
c++ "${flags[@]}" -c task_support/driver.c -o .task-build/driver.o
c++ "${flags[@]}" checks/test_editable_csg.cpp .task-build/driver.o "$lib" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in dependency geometry concurrency; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
