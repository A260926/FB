#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]]
# Clean rebuild of current restored sources, including the new production module.
rm -rf .task-build
cmake -S task_support -B .task-build -DOPENNURBS_BUILD_STATIC=ON -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release -DTASK_MODE="$mode"
cmake --build .task-build --target cage_baseline --parallel 4
.task-build/cage_baseline
if [[ $mode == target ]]; then
  cmake --build .task-build --target cage_fixed cage_demo cage_target --parallel 4
  .task-build/cage_fixed | tee .task-build/fixed.log
  grep -qx 'FIXED_CAGE_OK curved_rest apply global_ambiguity reflection ownership' .task-build/fixed.log
  rm -f .task-build/curvedcage.3dm
  .task-build/cage_demo .task-build/curvedcage.3dm
  .task-build/cage_fixed .task-build/curvedcage.3dm | tee .task-build/artifact.log
  grep -qx 'FIXED_3DM_OK vertices=6 faces=2 coordinates_normals_uv_colors' .task-build/artifact.log
  .task-build/target | tee .task-build/checks.log
  for group in inverse differential mesh; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" .task-build/checks.log
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' .task-build/checks.log
fi
