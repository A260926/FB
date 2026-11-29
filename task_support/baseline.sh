#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
cc -std=c11 example/bc5.c -lm -o "$scratch/bc5" && "$scratch/bc5"
