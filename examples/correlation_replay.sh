#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export PYTHONPATH="$PWD:$PWD/.demo-deps${PYTHONPATH:+:$PYTHONPATH}"
export MPLBACKEND=Agg OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
if [ -z "${MPLCONFIGDIR:-}" ]; then
  MPLCONFIGDIR=$(mktemp -d)
  export MPLCONFIGDIR
  trap 'rm -rf "$MPLCONFIGDIR"' EXIT HUP INT TERM
fi
python3 -B examples/correlation_replay.py
