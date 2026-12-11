#!/usr/bin/env bash
set -uo pipefail
ROOT=/Volumes/UserFBWorkspace/questions/FSF9EA8130AE82U70585R1212FC38B15D0/attempts/20261211T173647698204Z/repo
SRC="$ROOT/work/sweep4"
mkdir -p "$SRC"
cp "$ROOT/demo/wall_noise/input" "$SRC/input"
cd "$SRC"
sn=$1; st=$2
rm -f phi-*
LUDWIG_WN_AXIS=2 LUDWIG_WN_SN=$sn LUDWIG_WN_ST=$st "$ROOT/src/Ludwig.exe" > run.log 2>&1
for f in phi-0*.001-001; do t=${f#phi-}; t=${t%%.*}; t=$((10#$t)); [ "$t" -ge 2000 ] || continue; cat "$f"; done \
  | awk -v sn=$sn -v st=$st '{ z=(NR-1)%32; s[z]+=$1*$1; n[z]++ } END {
      bulk=0; for(z=2;z<30;z++) bulk+=s[z]/n[z]; bulk/=28;
      printf "sn %.2f st %.2f | r1 %.4f %.4f | r2 %.4f %.4f | bulk %.4e\n", sn,st,
        (s[0]/n[0])/bulk,(s[31]/n[31])/bulk,(s[1]/n[1])/bulk,(s[30]/n[30])/bulk,bulk }'
