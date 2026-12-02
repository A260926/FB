#!/usr/bin/env bash
# Build and run the jc_voronoi_motion acceptance + randomized differential
# suites in both the default float and the double JCV_REAL_TYPE configurations.
set -euo pipefail

cd "$(dirname "$0")/.."
mkdir -p build

if [ "${CC:-}" == "" ]; then CC=clang; fi
CFLAGS="-g -O2 -std=c11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -I src"
LDFLAGS="-lm"

if [ "${USE_ASAN:-}" != "" ]; then
    CFLAGS="$CFLAGS -fsanitize=address,undefined -fno-omit-frame-pointer"
    LDFLAGS="$LDFLAGS -fsanitize=address,undefined"
    echo "Using ASan/UBSan"
fi

DOUBLE_DEFS="-DJCV_REAL_TYPE=double -DJCV_ATAN2=atan2 -DJCV_SQRT=sqrt -DJCV_REAL_TYPE_EPSILON=DBL_EPSILON"

echo "== build motion_check (float) =="
$CC $CFLAGS task_support/motion_check.c $LDFLAGS -o build/motion_check
./build/motion_check > build/motion_check.log
tail -2 build/motion_check.log

echo "== build test_motion (float) =="
$CC $CFLAGS test/test_motion.c $LDFLAGS -o build/test_motion
./build/test_motion > build/test_motion.log
tail -2 build/test_motion.log

echo "== build motion_check (double real type) =="
$CC $CFLAGS $DOUBLE_DEFS task_support/motion_check.c $LDFLAGS -o build/motion_check_double
./build/motion_check_double > build/motion_check_double.log
tail -2 build/motion_check_double.log

echo "== build test_motion (double real type) =="
$CC $CFLAGS $DOUBLE_DEFS test/test_motion.c $LDFLAGS -o build/test_motion_double
./build/test_motion_double > build/test_motion_double.log
tail -2 build/test_motion_double.log

# C++ usability check of the header (the library ships a C++ test suite too).
echo "== syntax-check motion_check as C++11 =="
$CC -std=c++11 -x c++ -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -I src \
    task_support/motion_check.c -c -o build/motion_check_cxx.o

echo "ALL MOTION TEST BUILDS AND RUNS PASSED"
