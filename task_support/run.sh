#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_cases.c; fi
mkdir -p .task-build && cc -std=c11 -O2 -I. -c tiny_gltf_v3.c -o .task-build/tinygltf.o
if [[ $mode == target ]]; then
  test -s tinygltf_animation_properties.c && test -s examples/property_triangle.c && cc -std=c11 -O2 -I. task_support/public_consumer.c tinygltf_animation_properties.c .task-build/tinygltf.o -lm -o .task-build/public_consumer && .task-build/public_consumer && rm -f .task-build/property0.ppm .task-build/property1.ppm .task-build/property2.ppm && cc -std=c11 -O2 -I. examples/property_triangle.c tinygltf_animation_properties.c .task-build/tinygltf.o -lm -o .task-build/example && .task-build/example && test -s .task-build/property0.ppm && test -s .task-build/property1.ppm && test -s .task-build/property2.ppm && cc -std=c11 -O2 -I. tests/task_cases.c task_support/driver.c tinygltf_animation_properties.c .task-build/tinygltf.o -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c11 -O2 -I. task_support/baseline.c .task-build/tinygltf.o -lm -o .task-build/baseline && .task-build/baseline
