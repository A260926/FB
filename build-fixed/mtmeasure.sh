#!/bin/sh
# Measure heap behavior: total malloc counts at several iteration caps to
# derive the per-step slope, plus peak live bytes.
BIN="$1"; shift
OUT=$TMPDIR/mt.$$
prev=""
for i in 1 5 10 20; do
  DYLD_INSERT_LIBRARIES=$PWD/libmtrace.dylib MALLOC_TRACE_OUT=$OUT "$BIN" "$@" -i $i -q >/dev/null 2>&1
  line=$(cat $OUT)
  m=$(echo $line | sed 's/.*malloc=\([0-9]*\).*/\1/')
  c=$(echo $line | sed 's/.*calloc=\([0-9]*\).*/\1/')
  peak=$(echo $line | sed 's/.*peakLive=\([0-9]*\).*/\1/')
  echo "i=$i malloc=$m calloc=$c peak=$peak"
done
rm -f $OUT
