#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
action=${1:-baseline}
[[ $action == baseline || $action == target ]] || exit 2
bash task_support/build.sh task_support/baseline.cpp -o .build/baseline
.build/baseline
if [[ $action == target ]]; then
 test -s checks/color_target.cpp
 test -s examples/linear_material.cpp
 bash task_support/build.sh checks/color_target.cpp task_support/runner.cpp -o .build/target
 .build/target > .build/target.log 2>&1
 cat .build/target.log
 grep -Eq '^TARGET_OK cases=[0-9]+ assertions=[0-9]+$' .build/target.log
 bash task_support/build.sh examples/linear_material.cpp -o .build/example
 rm -f .build/linear.ppm
 .build/example .build/linear.ppm
 test -s .build/linear.ppm
 test "$(head -c 2 .build/linear.ppm)" = P6
 test "$(wc -c < .build/linear.ppm)" -gt 100
fi
