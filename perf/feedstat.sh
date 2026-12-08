#!/bin/sh
# Build feedstat + the parsing test driver straight from src/ (no cmake
# needed), run the parsing cases at read sizes 1..31, then feed the sample
# documents in a few block sizes.
set -e
cd "$(dirname "$0")/.."
OUT=${OUT:-build-feedstat}
mkdir -p "$OUT/include/yajl"
cp src/api/*.h "$OUT/include/yajl/"
sed -e 's/\${YAJL_MAJOR}/2/' -e 's/\${YAJL_MINOR}/1/' -e 's/\${YAJL_MICRO}/0/' \
    src/api/yajl_version.h.cmake > "$OUT/include/yajl/yajl_version.h"
CFLAGS=${CFLAGS:--O2}
cc $CFLAGS -I"$OUT/include" -Isrc perf/feedstat.c src/yajl*.c -o "$OUT/feedstat"
cc $CFLAGS -I"$OUT/include" -Isrc test/parsing/yajl_test.c src/yajl*.c -o "$OUT/yajl_test"

echo "== parsing cases, read sizes 1..31"
(cd test/parsing && sh run_tests.sh "../../$OUT/yajl_test" 2>&1 | grep -E "FAILURE|tests successful") || true

echo "== block feeding"
for f in perf/samples/*.json; do
    for b in 8 64 4096; do "$OUT/feedstat" -b $b "$f" || true; done
done
