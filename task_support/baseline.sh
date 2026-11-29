#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
${CXX:-c++} -std=c++17 -O2 -Iagg-src/include task_support/baseline.cpp agg-src/src/agg_curves.cpp agg-src/src/agg_trans_affine.cpp -o .task-build/baseline
.task-build/baseline
test -s .task-build/baseline.ppm
