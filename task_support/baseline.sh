#!/bin/sh
set -eu
mkdir -p build
  ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Iinclude src/*.c task_support/baseline.c -o build/decode-baseline
  ./build/decode-baseline
