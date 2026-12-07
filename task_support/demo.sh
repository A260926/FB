#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test -s checks/owner_target.cpp
test -s examples/owner_preview.cpp
source task_support/build.sh
"$compiler" "${common[@]}" examples/owner_preview.cpp "${libobjs[@]}" -o .task-build/owner_preview
rm -f .task-build/owned.ppm
.task-build/owner_preview .task-build/owned.ppm
test -s .task-build/owned.ppm
bash task_support/run.sh target
