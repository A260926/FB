#!/usr/bin/env bash
# Configure, build and run the record_probe example on the Ziolkowski setup.
# Uses the bundled Eigen headers and Homebrew libomp (macOS) for OpenMP.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build}"
OMP_PREFIX="${OMP_PREFIX:-/opt/homebrew/opt/libomp}"

if [ ! -x "$BUILD/examples/record_probe" ]; then
  cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DEigen3_DIR="$ROOT/third_party/eigen3/share/eigen3/cmake" \
    "-DOpenMP_CXX_FLAGS=-Xpreprocessor;-fopenmp;-I$OMP_PREFIX/include" \
    -DOpenMP_CXX_LIB_NAMES=omp -DOpenMP_omp_LIBRARY="$OMP_PREFIX/lib/libomp.dylib" \
    -DWITH_PYTHON=OFF -DWITH_OPENMP=ON -DWITH_CUDA=OFF -DWITH_TESTS=OFF \
    -DWITH_HDF5=OFF -DWITH_CPPTOOL=OFF -DWITH_DOXYGEN=OFF -DWITH_FORMAT=OFF >/dev/null
  cmake --build "$BUILD" -j2 --target record_probe >/dev/null
fi

P="$BUILD/examples/record_probe"
# 1 ps of propagation, probe field in the middle of the active region and
# the inversion over the whole device.
"$P" cpu-fdtd-2lvl-reg-cayley 1000 1e-12 "${1:-$BUILD/probe.txt}" \
  e:1e-15:75e-6 inv:5e-14
OMP_NUM_THREADS=2 "$P" cpu-fdtd-red-2lvl-reg-cayley 1000 1e-12 - \
  e:1e-15:75e-6 inv:5e-14
