#!/bin/bash
set -euo pipefail
rm -rf .task-build
mkdir -p .task-build/objects .task-build/include/ogg
cat > .task-build/include/ogg/config_types.h <<'TYPES'
#include <stdint.h>
typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;
typedef uint64_t ogg_uint64_t;
TYPES
for src in lib/*.c vendor/ogg/src/bitwise.c vendor/ogg/src/framing.c; do
 case "$src" in lib/barkmel.c|lib/tone.c|lib/psytune.c|lib/misc.c) continue;; esac
 cc -std=c99 -O1 -I.task-build/include -Iinclude -Ilib -Ivendor/ogg/include -c "$src" -o ".task-build/objects/$(basename "$src" .c).o"
done
ar rcs .task-build/libaudio.a .task-build/objects/*.o
