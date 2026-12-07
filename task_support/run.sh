#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in
  baseline) source_file=task_support/seed-smoke.c ;;
  target) source_file=task_support/rectangle-target.c; test -s "$source_file" || { echo "missing rectangle-target.c" >&2; exit 2; } ;;
  *) echo "usage: bash task_support/run.sh baseline|target" >&2; exit 2 ;;
esac
mkdir -p .task-build
cc -std=gnu99 -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L \
  -Isrc/tsm -Isrc/shared -Iexternal -Iexternal/wcwidth \
  "$source_file" src/tsm/*.c src/shared/shl-htable.c external/wcwidth/wcwidth.c \
  -o ".task-build/$mode"
".task-build/$mode"
