#!/bin/sh
# Run every task verification: the original hull.cpp baseline, the new
# attribution test suite, and the end-to-end groove demo + output checker.
#
# Usage: sh task_support/verify_all.sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(dirname "$SCRIPT_DIR")

# baseline.sh uses repo-relative include/ and example/ paths, so run the whole
# pipeline from the repository root regardless of the caller's CWD.
cd "$ROOT"

echo "=================================================================="
echo "== [1/3] baseline: example/hull.cpp (existing sync library entry) =="
echo "=================================================================="
sh "$SCRIPT_DIR/baseline.sh"

echo
echo "=================================================================="
echo "== [2/3] attribution library tests                                =="
echo "=================================================================="
sh "$SCRIPT_DIR/run_tests.sh"

echo
echo "=================================================================="
echo "== [3/3] groove attribution demo + color/output verification       =="
echo "=================================================================="
sh "$SCRIPT_DIR/run_attribution_demo.sh"

echo
echo "ALL VERIFICATION STAGES PASSED"
