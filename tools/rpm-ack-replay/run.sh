#!/usr/bin/env bash
# Build the RPM-ACK replay tool against the library sources and run it.
#   tools/rpm-ack-replay/run.sh [capture-file ...]
# Set SANITIZE=1 for an AddressSanitizer build.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${BUILD_DIR:-$ROOT/build/rpm-ack-replay}"
rm -rf "$OUT/obj"
mkdir -p "$OUT/obj"
CC="${CC:-cc}"
if [ "${SANITIZE:-0}" = 1 ]; then
  CFLAGS="${CFLAGS:--O1 -g -fno-omit-frame-pointer -fsanitize=address}"
else
  CFLAGS="${CFLAGS:--O2}"
fi
cd "$ROOT"
SRCS=$(ls src/bacnet/*.c src/bacnet/basic/sys/*.c | grep -vE '/(bramfs|bsramfs|mstimer)\.c$')
SRCS="$SRCS src/bacnet/basic/service/h_rpm_a.c"
printf '%s\n' $SRCS | xargs -P 4 -I{} sh -c \
  'o="$0/obj/$(echo {} | tr / _).o"; '"$CC $CFLAGS"' -w -Isrc -c {} -o "$o"' "$OUT"
$CC $CFLAGS -w -Isrc -o "$OUT/rpm_ack_replay" tools/rpm-ack-replay/rpm_ack_replay.c "$OUT"/obj/*.o
"$OUT/rpm_ack_replay" "$@"
