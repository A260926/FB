#!/bin/bash
set -euo pipefail
.task-build/baseline
sed '/^#version/d; /^#extension/d' .task-build/baseline.glsl > .task-build/baseline.glsl.h
${CXX:-c++} -std=c++17 -O1 -I. task_support/baseline_numeric.cpp -o .task-build/baseline-numeric
.task-build/baseline-numeric
