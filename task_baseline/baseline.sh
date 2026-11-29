#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -std=c++11 -Iinclude task_baseline/probe.cpp src/{Mesh2D,OnePole,Stk}.cpp -o "$out/probe"
"$out/probe"
printf '%s'\\n BASELINE_OK
