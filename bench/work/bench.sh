#!/usr/bin/env bash
# usage: bench.sh MM_BIN OUTDIR [n...]
set -euo pipefail
ROOT=/Volumes/UserFBWorkspace/questions/FSA03BF094A237U70462/attempts/20261211T173701809883Z/repo
MM=$1; OUT=$2; shift 2
mkdir -p "$OUT"
for n in "$@"; do
  d="$ROOT/bench/work/s$n"
  "$ROOT/bench/work/timeit.sh" "$MM" "$d" "$OUT/$n" "-x" "map-ont" "--no-long-join"
done
