#!/bin/bash
set -eu
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
"${CXX:-clang++}" -std=c++11 -O2 -Iinclude example.cpp -o "$exe"
"$exe"
