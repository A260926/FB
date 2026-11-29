#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/lic_target.cpp; fi
mkdir -p .task-build
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal -c rasterizer/renderer.cpp -o .task-build/renderer.o
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal -c rasterizer/math/utility.cpp -o .task-build/utility.o
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal -c rasterizer/texture.cpp -o .task-build/texture.o
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal -c external/stb_image/stb_impl.cpp -o .task-build/stb.o
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal checks/baseline.cpp .task-build/renderer.o .task-build/utility.o .task-build/texture.o .task-build/stb.o -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s rasterizer/surface_lic.h
test -s rasterizer/surface_lic.cpp
test -s examples/surface_lic.cpp
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal -include rasterizer/surface_lic.h -c rasterizer/surface_lic.cpp -o .task-build/lic.o
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal checks/api_consumer.cpp .task-build/lic.o .task-build/renderer.o .task-build/utility.o .task-build/texture.o .task-build/stb.o -o .task-build/api_consumer
.task-build/api_consumer
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal examples/surface_lic.cpp .task-build/lic.o .task-build/renderer.o .task-build/utility.o .task-build/texture.o .task-build/stb.o -o .task-build/example
output_dir=$(mktemp -d)
.task-build/example "$output_dir/surface.ppm"
test -s "$output_dir/surface.ppm"
${CXX:-c++} -std=c++20 -O1 -I. -Irasterizer -Iexternal task_support/driver.c checks/lic_target.cpp .task-build/lic.o .task-build/renderer.o .task-build/utility.o .task-build/texture.o .task-build/stb.o -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in topology transport convolution rendering; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
