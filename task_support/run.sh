#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/tilted_cases.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  test -s tilted_wave.hpp
test -s tilted_wave.cpp
test -s wave_fft.cpp
test -s wave_renderer.hpp
test -s wave_renderer.cpp
test -s examples/tilted_receiver.cpp
"${CXX:-c++}" -std=c++20 -O2 -pthread -DCPPTRACER_NO_MAIN -I. raytracer.cpp tilted_wave.cpp wave_fft.cpp wave_renderer.cpp tests/tilted_cases.cpp task_support/driver.c -o .task-build/target
"${CXX:-c++}" -std=c++20 -O2 -pthread -DCPPTRACER_NO_MAIN -I. raytracer.cpp tilted_wave.cpp wave_fft.cpp wave_renderer.cpp examples/tilted_receiver.cpp -o .task-build/demo
"${CXX:-c++}" -std=c++20 -O2 task_support/check_demo.cpp -o .task-build/check_demo
rm -rf .task-build/demo-output
mkdir -p .task-build/demo-output
.task-build/demo .task-build/demo-output
.task-build/check_demo .task-build/demo-output
"${CXX:-c++}" -std=c++20 -O2 -pthread -DCPPTRACER_NO_MAIN -I. raytracer.cpp tilted_wave.cpp wave_fft.cpp wave_renderer.cpp task_support/wave_probe.cpp -o .task-build/wave_probe
.task-build/wave_probe
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in spectrum adjoint pipeline; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
