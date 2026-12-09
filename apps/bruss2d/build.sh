#!/usr/bin/env bash
# Configure and build the trimmed SUNDIALS tree (ARKODE only) plus bruss2d.
#   apps/bruss2d/build.sh [build-dir] [extra cmake args...]
set -euo pipefail
here="$(cd "$(dirname "$0")/../.." && pwd)"
bdir="${1:-$here/build}"
shift || true
cmake -S "$here" -B "$bdir" \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_ARKODE=ON -DBUILD_CVODE=OFF -DBUILD_CVODES=OFF -DBUILD_IDA=OFF \
  -DBUILD_IDAS=OFF -DBUILD_KINSOL=OFF \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON \
  -DBUILD_FORTRAN_MODULE_INTERFACE=OFF -DBUILD_NVECTOR_MANYVECTOR=OFF \
  -DEXAMPLES_ENABLE_C=OFF -DEXAMPLES_ENABLE_CXX=OFF -DEXAMPLES_INSTALL=OFF \
  -DSUNDIALS_TEST_ENABLE_UNIT_TESTS=OFF -DBUILD_BENCHMARKS=OFF \
  -DENABLE_MPI=OFF -DENABLE_OPENMP=OFF -DENABLE_PTHREAD=OFF "$@"
cmake --build "$bdir" -j "${BUILD_JOBS:-4}" --target bruss2d
echo "built: $bdir/apps/bruss2d/bruss2d"
