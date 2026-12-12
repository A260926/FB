#!/bin/sh
set -eu
cd "$(dirname "$0")"
build="$(mktemp -d)"
trap 'rm -rf "$build"' EXIT
python3 -B rss_limit.py --rss-mb 2048 --timeout 40 -- cc -std=c99 -O2 demo.c -lm -o "$build/render"
python3 -B rss_limit.py --rss-mb 200 --timeout 10 -- /usr/bin/time -l "$build/render"
