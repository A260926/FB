#!/bin/sh
# Build and run the attribution library unit/lifecycle tests (hand math,
# contact rules, overlap conflict, degeneracy, transform invariance,
# generation-gated cache, VHACD sync + async cancel/ready semantics).
#
# Usage: sh task_support/run_tests.sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(dirname "$SCRIPT_DIR")
BUILD="$ROOT/build"

mkdir -p "$BUILD"
c++ -std=c++17 -O1 -pthread -I"$ROOT/include" \
    "$ROOT/test/attribution_test.cpp" \
    -o "$BUILD/attribution_test"

"$BUILD/attribution_test"
