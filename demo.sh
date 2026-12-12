#!/bin/bash
set -eu
cd "$(dirname "$0")"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cc -std=c99 -O2 -I. response-sweep.c hcubature.c pcubature.c -lm -o "$tmp/response-sweep"
"$tmp/response-sweep"
