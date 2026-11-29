#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
rm -f .task-build/baseline.pfm
.task-build/build/pbrt --quiet --nthreads 1 --outfile .task-build/baseline.pfm repro/mlt.pbrt
.task-build/build/task_pfm .task-build/baseline.pfm
