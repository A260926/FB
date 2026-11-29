#!/bin/bash
set -euo pipefail
mkdir -p .task-build
"${CXX:-c++}" -std=c++20 -O2 -pthread -DCPPTRACER_NO_MAIN -I. raytracer.cpp task_support/baseline.cpp -o .task-build/baseline
