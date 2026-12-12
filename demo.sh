#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cc -std=c99 -O2 -fwrapv preview.c -o "$work/preview"
"$work/preview"
