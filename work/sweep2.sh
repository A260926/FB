#!/usr/bin/env bash
# 2-layer wall-normal noise calibration sweep.
set -uo pipefail
ROOT=/Volumes/UserFBWorkspace/questions/FSF9EA8130AE82U70585R1212FC38B15D0/attempts/20261211T173647698204Z/repo
SRC="$ROOT/work/sweep2"
mkdir -p "$SRC"
cp "$ROOT/demo/wall_noise/input" "$SRC/input"
cd "$SRC"
s1=$1; s2=$2
rm -f phi-*
LUDWIG_WALL_NOISE_AXIS=2 LUDWIG_WALL_NOISE_SCALE=$s1 LUDWIG_WALL_NOISE_SCALE2=$s2 \
  "$ROOT/src/Ludwig.exe" > run.log 2>&1
for f in phi-0*.001-001; do t=${f#phi-}; t=${t%%.*}; t=$((10#$t)); [ "$t" -ge 2000 ] || continue; cat "$f"; done \
  | awk -v s1=$s1 -v s2=$s2 '{ z=(NR-1)%32; s[z]+=$1*$1; n[z]++ } END {
      bulk=0; for(z=2;z<30;z++) bulk+=s[z]/n[z]; bulk/=28;
      r1a=(s[0]/n[0])/bulk; r1b=(s[31]/n[31])/bulk;
      r2a=(s[1]/n[1])/bulk; r2b=(s[30]/n[30])/bulk;
      printf "s1 %.2f s2 %.2f | r1 %.4f %.4f | r2 %.4f %.4f | bulk %.4e\n",
        s1,s2,r1a,r1b,r2a,r2b,bulk }'
