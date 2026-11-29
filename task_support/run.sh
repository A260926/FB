#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/color_match_cases.cpp; fi
mkdir -p .task-build
rm -rf .task-build
cmake -S . -B .task-build/avs -DENABLE_PLUGINS=OFF -DENABLE_INTEL_SIMD=OFF -DENABLE_NEON_SIMD=OFF
cmake --build .task-build/avs -j 4
avs_link=(-L.task-build/avs/avs_core -lavisynth "-Wl,-rpath,$PWD/.task-build/avs/avs_core")
c++ -std=c++17 -Iavs_core/include task_support/baseline.cpp "${avs_link[@]}" -o .task-build/baseline

if [[ $mode == target ]]; then
  rm -f .task-build/target .task-build/consumer .task-build/demo .task-build/demo.rgba
c++ -std=c++17 -I. -Iavs_core/include task_support/driver.c tests/color_match_cases.cpp "${avs_link[@]}" -o .task-build/target
c++ -std=c++17 -Iavs_core/include task_support/consumer.cpp "${avs_link[@]}" -o .task-build/consumer
.task-build/consumer
c++ -std=c++17 -I. -Iavs_core/include examples/color_match_demo.cpp "${avs_link[@]}" -o .task-build/demo
.task-build/demo .task-build/demo.rgba
test "$(wc -c < .task-build/demo.rgba | tr -d ' ')" = 3840
c++ -std=c++17 task_support/verify_output.cpp -o .task-build/verify-output
.task-build/verify-output .task-build/demo.rgba 3840

  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in covariance sampling frames; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
