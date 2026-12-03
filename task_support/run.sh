#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/video-daala.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
case "$(uname -s)" in Darwin) dead=-Wl,-dead_strip;; *) dead=-Wl,--gc-sections;; esac
"${CC:-cc}" -std=c99 -O2 -ffunction-sections -fdata-sections "$dead" -Iinclude task_support/baseline.c src/mc.c -lm -o "$build/baseline"
"$build/baseline"
# Validation for unpadded external-reference planes: geometry-aware MC
# must match an independently edge-replicated padded reference.
"${CC:-cc}" -std=c99 -O2 -ffunction-sections -fdata-sections "$dead" \
  -Iinclude -Isrc task_support/test_unpadded_mc.c src/mc.c src/util.c \
  -lm -o "$build/test_unpadded_mc"
"$build/test_unpadded_mc"
