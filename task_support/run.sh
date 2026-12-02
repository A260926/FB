#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT

CXX="${CXX:-c++}"
CXXFLAGS="-O2 -std=c++17 -I CPP/Clipper2Lib/include"
CLI_SRC="CPP/Clipper2Lib/src/clipper.engine.cpp CPP/Clipper2Lib/src/clipper.triangulation.cpp"

# 1. Original Clipper2 baseline (Boolean + Triangulate call style unchanged).
$CXX $CXXFLAGS task_support/baseline.cpp $CLI_SRC -o "$out/check"
"$out/check"

# 2. Fixed-grid stepped-solid example with index-based seam/wall/volume checks.
$CXX $CXXFLAGS -I task_support task_support/step_example.cpp $CLI_SRC -o "$out/step_example"
"$out/step_example"

# 3. Focused self-tests for the new StepMesh interface and error contracts.
$CXX $CXXFLAGS -I task_support task_support/step_tests.cpp $CLI_SRC -o "$out/step_tests"
"$out/step_tests"
