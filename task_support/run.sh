#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/interface_stitch.cpp; fi
mkdir -p .task-build
if [[ $mode == target ]]; then
  test -s src/OpenVolumeMesh/Unstable/Topology/InterfaceStitch.hh
  test -s src/OpenVolumeMesh/Unstable/Topology/InterfaceStitch.cc
fi
cmake -S . -B .task-build/ovm -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS_DEBUG=-O0 -DBUILD_SHARED_LIBS=OFF -DOVM_ENABLE_UNITTESTS=OFF -DOVM_ENABLE_EXAMPLES=OFF -DOVM_ENABLE_APPLICATIONS=OFF -DOVM_BUILD_DOCUMENTATION=OFF
cmake --build .task-build/ovm --clean-first -j 4
if [[ $mode == target ]]; then
  # Force the requested source into the actual archive even before project CMake is edited.
  # The basename matches CMake archive members if the implementation also adds target_sources.
  c++ -std=c++17 -O0 -I. -Isrc -I.task-build/ovm/src -c src/OpenVolumeMesh/Unstable/Topology/InterfaceStitch.cc -o .task-build/InterfaceStitch.cc.o
  ar rcs .task-build/ovm/Build/lib/libOpenVolumeMeshd.a .task-build/InterfaceStitch.cc.o
fi
c++ -std=c++17 -O0 -I. -Isrc -I.task-build/ovm/src task_support/baseline.cpp .task-build/ovm/Build/lib/libOpenVolumeMeshd.a -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++17 -O0 -I. -Isrc -I.task-build/ovm/src -include src/OpenVolumeMesh/Unstable/Topology/InterfaceStitch.hh task_tests/interface_stitch.cpp task_support/driver.c .task-build/ovm/Build/lib/libOpenVolumeMeshd.a -o .task-build/target
c++ -std=c++17 -O0 -I. -Isrc -I.task-build/ovm/src task_support/api_probe.cpp .task-build/ovm/Build/lib/libOpenVolumeMeshd.a -o .task-build/api_probe
.task-build/api_probe
test -s examples/interface_stitch.cpp
c++ -std=c++17 -O0 -I. -Isrc -I.task-build/ovm/src examples/interface_stitch.cpp .task-build/ovm/Build/lib/libOpenVolumeMeshd.a -o .task-build/example
demo_dir=$(mktemp -d .task-build/demo.XXXXXX)
.task-build/example "$demo_dir"
test -s "$demo_dir/stitched.ovm"
test -s "$demo_dir/surface.obj"
grep -Eq '^OVM' "$demo_dir/stitched.ovm"
grep -Eq '^v ' "$demo_dir/surface.obj"
grep -Eq '^f ' "$demo_dir/surface.obj"
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in overlay closure attributes; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
