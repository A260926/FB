#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
.task-build/task_baseline
.task-build/pbrt --nthreads 1 task_support/baseline.pbrt
.task-build/task_baseline image .task-build/baseline.pfm
