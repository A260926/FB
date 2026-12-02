#!/usr/bin/env bash
#
# Build and run the ALAC parallel-encoder offline C++ tests, and cross-check
# the modified encoder's serial output against a build of the pristine
# upstream codec extracted from git HEAD.
#
# Usage: bash tests/run.sh
#
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CODEC="$REPO/codec"
BUILD="$REPO/tests/build"
REFSRC="$REPO/tests/refsrc"

CC="${CC:-clang}"
CXX="${CXX:-clang++}"
CFLAGS="-std=c11 -O2 -g -Wall -Wno-unused-function -Wno-unused-variable"
CXXFLAGS="-std=c++17 -O2 -g -Wall -Wno-deprecated-register -Wno-unused-variable -Wno-unused-const-variable"

rm -rf "$BUILD"
mkdir -p "$BUILD/obj_mod" "$BUILD/obj_ref"

C_SOURCES="EndianPortable ALACBitUtilities ag_enc ag_dec dp_enc dp_dec matrix_enc matrix_dec"

# build_codec <source-dir> <object-dir>
build_codec() {
	local srcdir="$1"
	local objdir="$2"
	local c
	for c in $C_SOURCES; do
		$CC $CFLAGS -I"$srcdir" -c "$srcdir/$c.c" -o "$objdir/$c.o"
	done
	$CXX $CXXFLAGS -I"$srcdir" -c "$srcdir/ALACEncoder.cpp" -o "$objdir/ALACEncoder.o"
	$CXX $CXXFLAGS -I"$srcdir" -c "$srcdir/ALACDecoder.cpp" -o "$objdir/ALACDecoder.o"
}

echo "==> Building modified codec objects"
build_codec "$CODEC" "$BUILD/obj_mod"

echo "==> Building parallel test binary"
$CXX $CXXFLAGS -I"$CODEC" \
	"$REPO/tests/alac_parallel_test.cpp" \
	"$BUILD/obj_mod/"*.o \
		-o "$BUILD/alac_test"

echo "==> Extracting pristine codec from git HEAD"
rm -rf "$REFSRC"
mkdir -p "$REFSRC"
git -C "$REPO" archive HEAD codec | tar -x -C "$REFSRC"

echo "==> Building pristine reference codec and dumper"
build_codec "$REFSRC/codec" "$BUILD/obj_ref"
$CXX $CXXFLAGS -I"$REFSRC/codec" \
	"$REPO/tests/ref_dump.cpp" \
	"$BUILD/obj_ref/"*.o \
		-o "$BUILD/alac_ref"

echo "==> Running parallel encoder test suite"
"$BUILD/alac_test"

echo "==> Cross-checking serial dumps vs pristine upstream encoder"
for cfg in "6 16" "8 24" "7 24"; do
	set -- $cfg
	ch="$1"; depth="$2"
	"$BUILD/alac_test" --dump-serial "$BUILD/serial_${ch}_${depth}.bin" "$ch" "$depth"
	"$BUILD/alac_ref"   "$BUILD/ref_${ch}_${depth}.bin"    "$ch" "$depth"
	cmp "$BUILD/serial_${ch}_${depth}.bin" "$BUILD/ref_${ch}_${depth}.bin"
	echo "    byte-identical to pristine: ${ch}ch/${depth}-bit"
done

echo
echo "ALL TEST BUILD/CHECK STEPS OK"
