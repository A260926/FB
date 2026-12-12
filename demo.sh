#!/bin/sh
set -eu
cd "$(dirname "$0")"
build="$(mktemp -d)"
trap 'rm -rf "$build"' EXIT
python3 -B rss_limit.py --rss-mb 2048 --timeout 40 -- sh build_local.sh "$build" _perlin.c
PYTHONPATH="$build" python3 -B rss_limit.py --rss-mb 200 --timeout 10 -- /usr/bin/time -l python3 -B demo.py
