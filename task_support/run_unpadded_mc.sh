#!/bin/sh
# Build and run the unpadded external-reference MC validation.
# Mirrors task_support/run.sh: standalone C99 build against the shared
# mc.c kernel (plus util.c for the C copy tables), no autotools needed.
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build=$(mktemp -d "${TMPDIR:-/tmp}/daala-unpadded-mc.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
case "$(uname -s)" in
  Darwin) dead=-Wl,-dead_strip ;;
  *) dead=-Wl,--gc-sections ;;
esac
CC="${CC:-cc}"

echo "== strict build =="
"$CC" -std=c99 -O2 -Wall -Wextra -Werror \
  -ffunction-sections -fdata-sections "$dead" \
  -I"$repo/include" -I"$repo/src" \
  "$repo/task_support/test_unpadded_mc.c" \
  "$repo/src/mc.c" "$repo/src/util.c" -lm \
  -o "$build/test_unpadded_mc"
"$build/test_unpadded_mc"

echo
echo "== sanitizer build (address + undefined behavior) =="
"$CC" -std=c99 -O1 -g -Wall -Wextra \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$repo/include" -I"$repo/src" \
  "$repo/task_support/test_unpadded_mc.c" \
  "$repo/src/mc.c" "$repo/src/util.c" -lm \
  -o "$build/test_unpadded_mc_san"
"$build/test_unpadded_mc_san"

echo
echo "task_support/test_unpadded_mc: all validation builds passed"
