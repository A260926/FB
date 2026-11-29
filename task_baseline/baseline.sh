#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -std=c++17 -Iinclude task_baseline/probe.cpp -o "$out/probe"
"$out/probe"
printf '%s'\\n BASELINE_OK
