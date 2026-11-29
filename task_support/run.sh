#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cc -O2 -std=c11 -I. task_support/baseline.c tiny_gltf_v3.c -lm -o "$out/check"; "$out/check"
