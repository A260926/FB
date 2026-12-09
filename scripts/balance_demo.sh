#!/usr/bin/env bash
# Serial build of Kripke and one solve with the particle balance edit enabled.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${KRIPKE_BUILD_DIR:-$ROOT/build}"
if [ ! -x "$BUILD/kripke.exe" ]; then
  cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DENABLE_MPI=Off -DENABLE_OPENMP=Off
  cmake --build "$BUILD" -j4
fi
"$BUILD/kripke.exe" --zones 16,16,16 --groups 16 --quad 4:12 --legendre 1 --niter 4 --balance "$@"
