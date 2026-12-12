#!/usr/bin/env bash
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cache=$(mktemp -d)
trap 'rm -rf "$cache"' EXIT
export MPLBACKEND=Agg MPLCONFIGDIR="$cache"
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
python3 -B "$here/return_levels.py"
