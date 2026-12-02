#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/morph-plan.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++11 -O1 -DMSDFGEN_PUBLIC= -DMSDFGEN_USE_CPP11 -I. \
    task_support/morph_regression.cpp core/*.cpp -o "$build_dir/morph_regression"
"$build_dir/morph_regression"
