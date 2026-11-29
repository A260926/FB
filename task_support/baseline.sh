#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
cc -std=gnu11 $(if [ "$(uname -s):$(uname -m)" = Darwin:arm64 ]; then echo "-U__aarch64__ -U__ARM_NEON"; fi) example/encode.c -o "$scratch/encode" && "$scratch/encode"
