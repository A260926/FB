#!/bin/sh
# Allocation-count and peak-heap comparison: fixed binary vs baseline binary.
# First arg = fixed binary, second arg = baseline binary, rest = lulesh args.
FIXED="$1"; BASE="$2"; shift 2
OUT=$TMPDIR/mtcmp.$$
measure() {
  DYLD_INSERT_LIBRARIES=$PWD/libmtrace.dylib MALLOC_TRACE_OUT=$OUT "$1" "$@" -i 20 -q >/dev/null 2>&1
  cat $OUT
}
echo "config: $*"
mf=$(measure "$FIXED" "$@"); mb=$(measure "$BASE" "$@")
echo "  fixed : $mf"
echo "  base  : $mb"
pkf=$(echo $mf | sed 's/.*peakLive=\([0-9]*\).*/\1/')
pkb=$(echo $mb | sed 's/.*peakLive=\([0-9]*\).*/\1/')
awk -v f="$pkf" -v b="$pkb" 'BEGIN{printf "  peak ratio fixed/base = %.4f (limit 0.85) -> %s\n", f/b, (f/b <= 0.85?"PASS":"FAIL")}'
rm -f $OUT
