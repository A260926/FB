#!/bin/sh
# Syntax/compile check for the platform-independent Daala sources in this
# trimmed tree. The task harness builds only mc.c; this additionally makes
# sure the mc.h/state.h geometry API additions do not break the shared
# encoder/decoder translation units. Architecture-specific directories
# (src/x86, src/arm) are intentionally excluded: they need the upstream
# autotools/intrinsics setup.
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build=$(mktemp -d "${TMPDIR:-/tmp}/daala-compile.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
CC="${CC:-cc}"
rc=0

for src in "$repo"/src/*.c; do
  name=$(basename "$src" .c)
  echo "== compile src/$name.c =="
  if ! "$CC" -std=c99 -O0 -Wall -Wextra \
      -I"$repo/include" -I"$repo/src" \
      -c "$src" -o "$build/$name.o" 2> "$build/$name.log"; then
    echo "FAILED: src/$name.c"
    cat "$build/$name.log"
    rc=1
  else
    #Show warnings only; never fail on pre-existing warning noise.
    if [ -s "$build/$name.log" ]; then
      cat "$build/$name.log"
    fi
  fi
done

if [ "$rc" -eq 0 ]; then
  echo "core sources compile cleanly"
fi
exit "$rc"
