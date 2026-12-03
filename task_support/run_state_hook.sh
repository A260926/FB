#!/bin/sh
# Integration check for the geometry-aware MC hook in the shared
# od_state_pred_block_from_setup() entry (encoder + decoder path).
# Links the standalone driver against every platform-independent core
# translation unit in src/ (architecture directories are excluded).
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build=$(mktemp -d "${TMPDIR:-/tmp}/daala-state-hook.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
CC="${CC:-cc}"

echo "== build state-hook integration test =="
"$CC" -std=c99 -O2 -Wall -Wextra \
  -I"$repo/include" -I"$repo/src" \
  "$repo/task_support/test_state_hook.c" \
  "$repo"/src/*.c \
  -lm \
  -o "$build/test_state_hook"

echo "== run state-hook integration test =="
"$build/test_state_hook"
