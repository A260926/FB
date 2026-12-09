#!/bin/sh
# Compare fixed vs baseline peak heap and steady-state alloc flatness.
FIXED=./lulesh2.0
BASE=../build-baseline/lulesh2.0
OUT=$TMPDIR/peak.$$
for args in \
  "-s 8 -r 1" "-s 8 -r 200 -b 4 -c 3" \
  "-s 10 -r 1" "-s 10 -r 11 -b 1 -c 1" "-s 10 -r 200 -b 5 -c 4" \
  "-s 12 -r 11 -c 2" \
  "-s 16 -r 1" "-s 16 -r 40 -b 2 -c 3" "-s 16 -r 200 -b 4 -c 2" \
  "-s 20 -r 11 -b 3 -c 2"; do
  DYLD_INSERT_LIBRARIES=$PWD/libmtrace.dylib MALLOC_TRACE_OUT=$OUT $FIXED $args -i 20 -q >/dev/null 2>&1
  f=$(cat $OUT)
  DYLD_INSERT_LIBRARIES=$PWD/libmtrace.dylib MALLOC_TRACE_OUT=$OUT $BASE $args -i 20 -q >/dev/null 2>&1
  b=$(cat $OUT)
  fp=$(echo $f | sed 's/.*peakLive=\([0-9]*\).*/\1/'); fm=$(echo $f | sed 's/malloc=\([0-9]*\).*/\1/')
  bp=$(echo $b | sed 's/.*peakLive=\([0-9]*\).*/\1/'); bm=$(echo $b | sed 's/malloc=\([0-9]*\).*/\1/')
  ratio=$(awk -v x=$fp -v y=$bp 'BEGIN{printf "%.4f", x/y}')
  verdict=$(awk -v r=$ratio 'BEGIN{print (r<=0.85)?"PASS":"FAIL"}')
  printf "%-22s fixedMalloc=%-6s baseMalloc=%-7s fixedPeak=%-9s basePeak=%-9s ratio=%s %s\n" \
    "$args" "$fm" "$bm" "$fp" "$bp" "$ratio" "$verdict"
done
rm -f $OUT
