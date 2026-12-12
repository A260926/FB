#!/bin/bash
# Reproduce the group's validation cases.
set -uo pipefail
ROOT=/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo
BIN="$ROOT/build/validation/Source/fdtd3d"
STATS="$ROOT/build/field_stats_py.py"
WORK="${WORK:-$TMPDIR/valwork}"
rm -rf "$WORK"; mkdir -p "$WORK"
COMMON="--dx 0.0005 --wavelength 0.01 --log-level 0"

echo "== plane wave 2D TMz 80x80 =="
for phi in 0 45 135 180 270; do
  d="$WORK/pw$phi"; mkdir -p "$d"
  ( cd "$d" && timeout 300 "$BIN" --2d-tmz --size x:80,y:80 --time-steps 300 --angle-teta 90 --angle-phi $phi --angle-psi 90 \
     --use-pml --pml-size x:10,y:10 --use-tfsf --tfsf-size-left x:15,y:15 --tfsf-size-right x:15,y:15 \
     --save-res --save-as-txt $COMMON ) > "$d/log" 2>&1
  rc=$?
  if [ $rc -ne 0 ]; then echo "phi=$phi: solver failed rc=$rc  $(tail -1 "$d/log")"; continue; fi
  echo "phi=$phi leakage=$(python3 "$STATS" leak "$d" 80,80 Ez 10 15)"
done

echo "== point source 2D 81x81 =="
d="$WORK/ps"; mkdir -p "$d"
( cd "$d" && timeout 300 "$BIN" --2d-tmz --size x:81,y:81 --time-steps 200 --use-pml --pml-size x:10,y:10 \
   --point-source x:40,y:40 --point-source-ez --save-res --save-as-txt $COMMON ) > "$d/log" 2>&1
echo "asymmetry=$(python3 "$STATS" swap "$d" 81,81 Ez)"

echo "== 4000x20 memory =="
rss() { /usr/bin/time -l "$@" 2>&1 >/dev/null | awk '/maximum resident set size/ {printf "%.2f MiB", $1/1048576}'; }
cd "$WORK"
echo "point source: $(rss "$BIN" --2d-tmz --size x:4000,y:20 --time-steps 20 --use-pml --pml-size x:10,y:4 --point-source x:2000,y:10 --point-source-ez $COMMON)"
echo "TF/SF:        $(rss "$BIN" --2d-tmz --size x:4000,y:20 --time-steps 20 --use-pml --pml-size x:10,y:4 --use-tfsf --tfsf-size-left x:14,y:6 --tfsf-size-right x:14,y:6 --angle-teta 90 --angle-phi 0 --angle-psi 90 $COMMON)"
