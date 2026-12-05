#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/smith_walk.cpp; fi
mkdir -p .task-build
cmake -S . -B .task-build/upstream -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" -DBUILD_SHARED_LIBS=OFF -DYAFARAY_BUILD_TESTS=OFF -DYAFARAY_FAST_MATH=OFF -DYAFARAY_FAST_TRIG=OFF -DYAFARAY_WITH_FREETYPE=OFF -DYAFARAY_WITH_JPEG=OFF -DYAFARAY_WITH_OPENCV=OFF -DYAFARAY_WITH_OPENEXR=OFF -DYAFARAY_WITH_PNG=OFF -DYAFARAY_WITH_TIFF=OFF >.task-build/configure.log 2>&1
cmake --build .task-build/upstream --parallel "${TASK_JOBS:-3}" >.task-build/build.log 2>&1
cc -std=c11 -Iinclude/public_api -I.task-build/upstream/include -c task_support/baseline.c -o .task-build/baseline.o
c++ .task-build/baseline.o .task-build/upstream/src/libyafaray4.a -pthread -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s include/material/material_smith_conductor.h
test -s src/material/material_smith_conductor.cc
test -s examples/smith_walk.c
c++ -std=c++17 -O1 -I. -Iinclude -I.task-build/upstream/include -c src/material/material_smith_conductor.cc -o .task-build/smith-force.o
c++ -std=c++17 -O1 -I. -Iinclude -I.task-build/upstream/include task_support/driver.c task_tests/smith_walk.cpp .task-build/smith-force.o .task-build/upstream/src/libyafaray4.a -pthread -o .task-build/target
cc -std=c11 -Iinclude/public_api -I.task-build/upstream/include -c examples/smith_walk.c -o .task-build/demo.o
c++ .task-build/demo.o .task-build/smith-force.o .task-build/upstream/src/libyafaray4.a -pthread -o .task-build/demo
mkdir -p .task-build/demo-output
rm -f .task-build/demo-output/smith.ppm .task-build/demo-output/smith.csv
.task-build/demo .task-build/demo-output
test -s .task-build/demo-output/smith.ppm
test -s .task-build/demo-output/smith.csv
  output_log=$(mktemp 2>/dev/null || mktemp ./.task-build/task-support.XXXXXX)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in height scattering transport; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
