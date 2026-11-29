#!/bin/sh
set -eu
mkdir -p build
  ${CC:-cc} -std=c11 -O2 -Wall -Wextra -I. cutils.c libunicode.c libregexp.c task_support/baseline.c -o build/regexp-baseline
  ./build/regexp-baseline
