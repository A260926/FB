#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
c++ -std=c++11 -O2 -Dcimg_display=0 -Iexternal/glm -Iexternal/CImg checks/baseline.cpp fit/dds.cpp -o .task-build/baseline
.task-build/baseline
