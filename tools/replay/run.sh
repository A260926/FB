#!/bin/sh
# Builds the protocol replay tool against the library's parser and buffer
# code and runs it. Usage: tools/replay/run.sh [rounds] [min-read] [max-read]
set -e
cd "$(dirname "$0")"
S=../../src
OUT=${TMPDIR:-/tmp}/nats-replay.$$
mkdir -p "$OUT"
trap 'rm -rf "$OUT"' EXIT
CF="-O1 -g -std=gnu99 -w -I$S -I$S/include"
R="-Dmalloc=rp_malloc -Drealloc=rp_realloc -Dcalloc=rp_calloc -Dfree=rp_free -Dstrdup=rp_strdup"
for f in parser buf util status; do
    ${CC:-cc} -c $CF $R $S/$f.c -o "$OUT/$f.o"
done
${CC:-cc} -c $CF replay.c -o "$OUT/replay.o"
case "$(uname -s)" in
    Darwin) LF="-Wl,-undefined,dynamic_lookup" ;;
    *)      LF="-Wl,--unresolved-symbols=ignore-all" ;;
esac
${CC:-cc} -o "$OUT/replay" "$OUT/replay.o" "$OUT/parser.o" "$OUT/buf.o" "$OUT/util.o" "$OUT/status.o" $LF 2>/dev/null
"$OUT/replay" "$@"
