#!/bin/bash
set -euo pipefail
mkdir -p .task-build
c++ -std=c++17 -O2 -I . task_support/baseline.cpp -o .task-build/baseline
