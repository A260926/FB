#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/cy-elim.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM
"${CXX:-c++}" -std=c++17 -DCY_NO_INTRIN_H -O2 -I. task_support/baseline.cpp -o "$build_dir/baseline"
"$build_dir/baseline"
