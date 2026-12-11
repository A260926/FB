#!/usr/bin/env bash
# Calibration sweep for the wall-normal noise scale (temporary knob).
set -uo pipefail
ROOT=/Volumes/UserFBWorkspace/questions/FSF9EA8130AE82U70585R1212FC38B15D0/attempts/20261211T173647698204Z/repo
SRC="$ROOT/work/sweep"
mkdir -p "$SRC"
cp "$ROOT/demo/wall_noise/input" "$SRC/input"
cd "$SRC"
for s in "$@"; do
  rm -f phi-*
  LUDWIG_WALL_NOISE_AXIS=2 LUDWIG_WALL_NOISE_SCALE=$s "$ROOT/src/Ludwig.exe" > run.log 2>&1
  line=$(for f in phi-0*.001-001; do t=${f#phi-}; t=${t%%.*}; t=$((10#$t)); [ "$t" -ge 2000 ] || continue; cat "$f"; done \
    | awk '{ z=(NR-1)%32; s[z]+=$1*$1; n[z]++ } END {
        bulk=0; for(z=2;z<30;z++) bulk+=s[z]/n[z]; bulk/=28;
        printf "scale %s  r1 %.4f r2 %.4f  wall1 %.4e wall32 %.4e bulk %.4e",
          "'"$s"'", (s[0]/n[0])/bulk, (s[1]/n[1])/bulk, s[0]/n[0], s[31]/n[31], bulk }')
  echo "$line"
done
