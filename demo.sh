#!/bin/sh
set -eu
cd "$(dirname "$0")"
cache="$(mktemp -d)"
trap 'rm -rf "$cache"' EXIT
export PYTHONPATH="$PWD/src" MPLCONFIGDIR="$cache"
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
python3 -B rss_limit.py --rss-mb 200 --timeout 25 -- /usr/bin/time -l python3 -B demo.py
