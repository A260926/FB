#!/bin/sh
# Builds tools/proof/proof against the library sources in src/libdither.
set -e
cd "$(dirname "$0")/../.."
L=src/libdither
mkdir -p build/proof
clang -std=c11 -O2 -w -I"$L" $(find "$L" -name '*.c' | sort) tools/proof/proof.c -lm -o build/proof/proof
echo "built build/proof/proof"
