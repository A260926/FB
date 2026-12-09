#!/bin/sh
# Builds tools/verify/verify against the library sources in src/libdither.
set -e
cd "$(dirname "$0")/../.."
L=src/libdither
mkdir -p build/verify
clang -std=c11 -O2 -w -I"$L" $(find "$L" -name '*.c' | sort) tools/verify/verify.c -lm -o build/verify/verify
echo "built build/verify/verify"
