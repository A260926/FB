#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/polar_texture.cpp; fi
mkdir -p .task-build
polar_objects=""
if [[ $mode == target ]]; then
  test -s src/polar/texture.hpp
  test -s src/polar/texture.cpp
  c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -include src/polar/texture.hpp -include src/polar/transport.hpp -include src/polar/inverse.hpp -c src/polar/texture.cpp -o .task-build/polar_texture.o
  test -s src/polar/transport.hpp
  test -s src/polar/transport.cpp
  c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -include src/polar/texture.hpp -include src/polar/transport.hpp -include src/polar/inverse.hpp -c src/polar/transport.cpp -o .task-build/polar_transport.o
  test -s src/polar/inverse.hpp
  test -s src/polar/inverse.cpp
  c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -include src/polar/texture.hpp -include src/polar/transport.hpp -include src/polar/inverse.hpp -c src/polar/inverse.cpp -o .task-build/polar_inverse.o
  polar_objects=".task-build/polar_texture.o .task-build/polar_transport.o .task-build/polar_inverse.o"
fi
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -c src/camera/camera.cpp -o .task-build/core_0.o
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -c src/light/light.cpp -o .task-build/core_1.o
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -c src/ray_tracer/objects.cpp -o .task-build/core_2.o
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -c src/ray_tracer/ray_tracer.cpp -o .task-build/core_3.o
core_objects=".task-build/core_0.o .task-build/core_1.o .task-build/core_2.o .task-build/core_3.o"
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. task_support/baseline.cpp $core_objects $polar_objects -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s examples/polar_texture.cpp
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. task_support/api_probe.cpp $core_objects $polar_objects -o .task-build/api_probe
.task-build/api_probe
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. -x c++ task_support/driver.c tests/polar_texture.cpp -x none $core_objects $polar_objects -o .task-build/target
c++ -std=c++17 -O2 -Isrc/math -Isrc/common -Isrc/light -Isrc/camera -Isrc/ppm_writer -Isrc/ray_tracer -Isrc/polar -I. examples/polar_texture.cpp $core_objects $polar_objects -o .task-build/example
output_dir=$(mktemp -d .task-build/demo.XXXXXX)
.task-build/example "$output_dir"
test -s "$output_dir/before.ppm"
test -s "$output_dir/after.ppm"
test -s "$output_dir/fit.csv"
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in transport operators inverse; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
