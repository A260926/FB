#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [ "$mode" = baseline ]; then
 make -s -j4 -f task_support/build.mk .task_build/baseline
 .task_build/baseline
elif [ "$mode" = target ]; then
 for f in DragonBones/src/dragonBones/animation/AnimationCheckpoint.h DragonBones/src/dragonBones/animation/AnimationCheckpoint.cpp tests/animation_checkpoint.cpp examples/animation_checkpoint.cpp; do test -s "$f" || { echo "missing $f" >&2; exit 2; }; done
 make -s -j4 -f task_support/build.mk .task_build/target .task_build/example
 .task_build/target
 .task_build/example
 bash task_support/run.sh baseline
else exit 2; fi
