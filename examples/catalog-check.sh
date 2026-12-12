#!/bin/sh
set -eu

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cd "$(dirname "$0")/.."
cc -O2 -std=gnu11 -I src examples/catalog-check.c src/transform.c src/nutation.c \
    src/dynamical_time.c src/utility.c src/sidereal_time.c src/precession.c -lm -o "$out/catalog-check"
"$out/catalog-check"
