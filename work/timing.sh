#!/usr/bin/env bash
# Controlled A/B timing using the in-code timer statistics.
set -uo pipefail
ROOT=/Volumes/UserFBWorkspace/questions/FSF9EA8130AE82U70585R1212FC38B15D0/attempts/20261211T173647698204Z/repo
BIN=$1; TAG=$2; N=${3:-3}
WORK="$ROOT/work/timing_$TAG"
mkdir -p "$WORK"
cp "$ROOT/demo/wall_noise/input" "$WORK/input"
cd "$WORK"
for i in $(seq 1 $N); do
  rm -f phi-*
  "$BIN" > run_$i.log 2>&1
  awk '/Total:/{t=$4} /phi gradients:/{g=$4} /phi update:/{u=$4}
       END{printf "%s run %d  total %.3f  gradients %.3f  update %.3f\n",
              "'"$TAG"'", '"$i"', t, g, u}' run_$i.log
done
