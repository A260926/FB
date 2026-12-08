#!/usr/bin/env bash
# Build the library and the startup probe, then replay the two data directories
# copied back from the order service:
#   aged-orders     a node whose workers are restarted all day long
#   powercut-orders a node that lost power while it was running
# usage: tools/startup_probe.sh [aged|powercut|all] [runs]
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
which="${1:-all}"
runs="${2:-5}"
build="${BUILD_DIR:-$here/build-probe}"

cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DTIDESDB_BUILD_TESTS=OFF \
    -DTIDESDB_WITH_SNAPPY=OFF -DTIDESDB_WITH_LZ4=OFF -DTIDESDB_WITH_ZSTD=OFF >/dev/null
cmake --build "$build" -j4 >"$build.log" 2>&1 || { tail -20 "$build.log"; exit 1; }
cc -O2 -I"$here/include" -I"$build/include" "$here/tools/startup_probe.c" -L"$build" -ltidesdb \
    -Wl,-rpath,"$build" -o "$build/startup_probe"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

if [ "$which" = aged ] || [ "$which" = all ]; then
    tar -xJf "$here/tools/fixtures/aged-orders.tar.xz" -C "$work"
    echo "== aged-orders: workers killed right after start, $runs restarts"
    "$build/startup_probe" "$work/aged-orders" "$runs"
fi
if [ "$which" = powercut ] || [ "$which" = all ]; then
    tar -xJf "$here/tools/fixtures/powercut-orders.tar.xz" -C "$work"
    echo "== powercut-orders: clean restarts after the power cut"
    "$build/startup_probe" "$work/powercut-orders" 3 --clean
fi
