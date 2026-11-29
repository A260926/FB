#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/video-daala.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
case "$(uname -s)" in Darwin) dead=-Wl,-dead_strip;; *) dead=-Wl,--gc-sections;; esac
"${CC:-cc}" -std=c99 -O2 -ffunction-sections -fdata-sections "$dead" -Iinclude task_support/baseline.c src/mc.c -lm -o "$build/baseline"
"$build/baseline"
