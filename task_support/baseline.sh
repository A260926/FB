#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
extra_libs=(-lm)
if [[ $(uname -s) == Linux ]]; then extra_libs=(-lm -ldl); fi
${CC:-cc} -std=c99 -O2 -I. -IExampleAndTestDeps task_support/baseline.c ExampleAndTestDeps/GL/gl3w.c "${extra_libs[@]}" -o .task-build/baseline
.task-build/baseline
test -s .task-build/baseline.obj
