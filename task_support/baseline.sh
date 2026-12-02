#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/morph-edge.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++11 -O1 -DMSDFGEN_PUBLIC= -DMSDFGEN_USE_CPP11 -I. \
    task_support/baseline.cpp core/*.cpp -o "$build_dir/baseline"
"$build_dir/baseline"

# Extended regression for the reusable morph edge coloring plan.
sh "$(dirname "$0")/morph_regression.sh"
