#!/bin/bash
set -eu
cd "$(dirname "$0")"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
cc -O2 -std=c11 -DTIGR_HEADLESS -I . tigr.c preview.c -o "$scratch/preview"
"$scratch/preview"
