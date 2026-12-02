#!/usr/bin/env bash
#
# Build the offline test with ThreadSanitizer against the modified codec and
# run it.  This checks the intra-packet worker pool and the test schedulers
# for data races / missing synchronization.
#
# Usage: bash tests/run_tsan.sh
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CODEC="$REPO/codec"
BUILD="$REPO/tests/build-tsan"

CC="${CC:-clang}"
CXX="${CXX:-clang++}"
SAN="-fsanitize=thread -g -O1 -fno-omit-frame-pointer"
CFLAGS="$SAN -std=c11 -Wall -Wno-unused-function -Wno-unused-variable"
CXXFLAGS="$SAN -std=c++17 -Wall -Wno-deprecated-register -Wno-unused-variable -Wno-unused-const-variable -I$CODEC"

rm -rf "$BUILD"
mkdir -p "$BUILD/obj"

for c in EndianPortable ALACBitUtilities ag_enc ag_dec dp_enc dp_dec matrix_enc matrix_dec; do
	$CC $CFLAGS -I"$CODEC" -c "$CODEC/$c.c" -o "$BUILD/obj/$c.o"
done
$CXX $CXXFLAGS -I"$CODEC" -c "$CODEC/ALACEncoder.cpp" -o "$BUILD/obj/ALACEncoder.o"
$CXX $CXXFLAGS -I"$CODEC" -c "$CODEC/ALACDecoder.cpp" -o "$BUILD/obj/ALACDecoder.o"

$CXX $CXXFLAGS \
	"$REPO/tests/alac_parallel_test.cpp" \
	"$BUILD/obj/"*.o \
		-o "$BUILD/alac_test_tsan"

export TSAN_OPTIONS="halt_on_error=1 second_deadlock_stack=1"
"$BUILD/alac_test_tsan"
echo "TSAN RUN CLEAN"
