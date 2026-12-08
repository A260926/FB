#!/usr/bin/env bash
# Build the library and replay the snapshot churn workload.
# Extra key=value arguments are passed to the tool (see tools/snapshot_churn.cc).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build}"
JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
  -DLEVELDB_BUILD_TESTS=OFF -DLEVELDB_BUILD_BENCHMARKS=OFF \
  -DLEVELDB_INSTALL=OFF >/dev/null
cmake --build "$BUILD" --target leveldb -j "$JOBS" >/dev/null
"${CXX:-c++}" -std=c++17 -O2 -fno-rtti -I"$ROOT/include" \
  "$ROOT/tools/snapshot_churn.cc" "$BUILD/libleveldb.a" -lpthread \
  -o "$BUILD/snapshot_churn"
DB="$(mktemp -d "${TMPDIR:-/tmp}/churn.XXXXXX")"
trap 'rm -rf "$DB"' EXIT
"$BUILD/snapshot_churn" "$DB/db" "$@"
