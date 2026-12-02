#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -O2 -std=c++17 -I include -I dependencies/glm task_support/baseline.cpp -o "$out/check"; "$out/check"
c++ -O2 -std=c++17 -I include -I dependencies/glm task_support/curvature_check.cpp -o "$out/curvature_check"; "$out/curvature_check"
