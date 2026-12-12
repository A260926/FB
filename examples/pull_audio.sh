#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"${CC:-cc}" -std=c11 -O2 -include examples/pull_copy_hooks.h -I. -c sonic.c -o "$work/sonic.o"
"${CC:-cc}" -std=c11 -O2 -I. examples/pull_audio.c "$work/sonic.o" -lm -o "$work/pull"
"$work/pull"
