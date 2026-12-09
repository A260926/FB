#!/bin/sh
# run_all.sh : build and run the verification suite for the hardened
# FSE / Huff0 block decoders.
#
#   ./build_tests/run_all.sh            # standard run
#   QUICK=1 ./build_tests/run_all.sh    # shorter run
#
# Requires clang with ASan/UBSan support.  Run from the repository root.

set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
LIB="$ROOT/lib"
BT="$ROOT/build_tests"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -g -O1"
SRCS="$LIB/entropy_common.c $LIB/hist.c $LIB/fse_decompress.c $LIB/fse_compress.c $LIB/huf_compress.c $LIB/huf_decompress.c"

if [ -n "$QUICK" ]; then R1=2000; R2=800; R3=50000; else R1=8000; R2=3000; R3=300000; fi

echo "== 1. upstream test-suite (make -C programs test) =="
make -C "$ROOT/programs" test 2>&1 | grep -E "All .* tests passed|FAIL|Error" || true

echo "== 2. adversarial block harness (all public decoders, ASan/UBSan) =="
clang $SAN -I"$LIB" "$BT/harness.c" $SRCS -o "$BT/harness_asan"
"$BT/harness_asan" -i$R1

echo "== 3. extended harness (usingDTable / DCtx / hufOnly / table readers) =="
clang $SAN -I"$LIB" "$BT/harness2.c" $SRCS -o "$BT/harness2_asan"
"$BT/harness2_asan" -i$R2

echo "== 4. header/table parser fuzz =="
clang $SAN -I"$LIB" "$BT/header_fuzz.c" $SRCS -o "$BT/header_fuzz"
"$BT/header_fuzz" $R3

echo "== 5. byte-identical decode vs pristine library =="
mkdir -p "$BT/refobj"
for f in entropy_common hist fse_compress fse_decompress huf_compress huf_decompress; do
    clang -c -O2 -Wno-macro-redefined -I"$BT/ref" -include "$BT/ref/prefix.h" \
          "$BT/ref/$f.c" -o "$BT/refobj/$f.o"
done
clang -O2 -I"$LIB" "$BT/differential.c" $SRCS "$BT"/refobj/*.o -o "$BT/differential"
"$BT/differential" -i2000

echo "== 6. decode heap peak (expect 0 bytes; pristine library used 131088) =="
clang -O2 -I"$LIB" -Dmalloc=HC_malloc -Dfree=HC_free -Dcalloc=HC_calloc -Drealloc=HC_realloc \
      "$BT/heapcheck.c" $SRCS -o "$BT/heapcheck"
"$BT/heapcheck"

echo "== 7. decode throughput vs pristine library (must stay >= 2/3) =="
clang -O3 -I"$LIB" "$BT/speedcheck.c" $SRCS "$BT"/refobj/*.o -o "$BT/speedcheck"
"$BT/speedcheck" -i300 -m0
"$BT/speedcheck" -i300 -m2

echo "all checks completed"
