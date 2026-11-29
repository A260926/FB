#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -O2 -std=c++17 -I src task_support/baseline.cpp src/polypartition.cpp -o "$out/check"; "$out/check"
