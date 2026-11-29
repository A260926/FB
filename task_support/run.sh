#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -O2 -std=c++17 -I CPP/Clipper2Lib/include task_support/baseline.cpp CPP/Clipper2Lib/src/clipper.engine.cpp CPP/Clipper2Lib/src/clipper.triangulation.cpp -o "$out/check"; "$out/check"
