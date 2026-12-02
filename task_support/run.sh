#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cc -O2 -std=c11 -I src task_support/baseline.c -lm -o "$out/check"; "$out/check"

# Motion-event API acceptance checks: fixed flip / close double swap /
# non-triggering cocircularity, reverse playback, window cross-checks and
# explicit failure cases.
cc -O2 -std=c11 -I src task_support/motion_check.c -lm -o "$out/motion_check"
"$out/motion_check"
