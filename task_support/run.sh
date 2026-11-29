#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ ${1:-baseline} == witness ]]; then
  bash task_support/checks.sh baseline
  exec .task-build/baseline 4
fi
exec bash task_support/checks.sh "${1:-baseline}"
