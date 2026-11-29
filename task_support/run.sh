#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]]
if [[ $mode == target ]];then test -s test/CirclePacking_task_test.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]];then bash task_support/target.sh; fi
.task-build/baseline
