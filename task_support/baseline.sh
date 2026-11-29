#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
"${CXX:-c++}" -std=c++17 -O2 -pthread -I. task_support/library.cpp checks/baseline.cpp -o .task-build/baseline
.task-build/baseline
for name in tiny_bvh_axis_ray_test tiny_bvh_double_test tiny_bvh_tlas_state_test tiny_bvh_simd_reference_test; do
 "${CXX:-c++}" -std=c++17 -O2 -pthread -I. "tests/$name.cpp" -o ".task-build/$name"
 ".task-build/$name"
done
echo 'UPSTREAM_TESTS 4 PASS'
