#!/bin/bash
# Validation cases used by the group before trusting a new fdtd3d build:
#   1. plane wave in vacuum, TF/SF, incident from several directions
#   2. point source in the centre of a square box closed by PML
#   3. long thin waveguide-like domain with TF/SF on and off
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build/validation}"
mkdir -p "$BUILD"
(cd "$BUILD" && cmake "$ROOT" -DCMAKE_BUILD_TYPE=Release -DSOLVER_DIM_MODES=TMZ,DIM3 >/dev/null 2>&1 && make -j4 fdtd3d >/dev/null 2>&1)
BIN="$BUILD/Source/fdtd3d"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

COMMON="--dx 0.0005 --wavelength 0.01 --log-level 0"

echo "== plane wave, 2D TMz 80x80, TF/SF leakage (scattered / total) =="
for phi in 0 45 135 180 270; do
  d="$WORK/pw$phi"; mkdir -p "$d"
  (cd "$d" && "$BIN" --2d-tmz --size x:80,y:80 --time-steps 300 --angle-teta 90 --angle-phi $phi --angle-psi 90 \
     --use-pml --pml-size x:10,y:10 --use-tfsf --tfsf-size-left x:15,y:15 --tfsf-size-right x:15,y:15 \
     --save-res --save-as-txt $COMMON >/dev/null 2>&1) 2>/dev/null || { echo "phi=$phi: solver failed"; continue; }
  echo "phi=$phi leakage=$(python3 "$HERE/field_stats.py" leak "$d" 80,80 Ez 10 15)"
done

echo "== point source, 2D TMz 81x81 with PML, x<->y asymmetry of Ez =="
d="$WORK/ps"; mkdir -p "$d"
(cd "$d" && "$BIN" --2d-tmz --size x:81,y:81 --time-steps 200 --use-pml --pml-size x:10,y:10 \
   --point-source x:40,y:40 --point-source-ez --save-res --save-as-txt $COMMON >/dev/null 2>&1)
echo "asymmetry=$(python3 "$HERE/field_stats.py" swap "$d" 81,81 Ez)"

echo "== 4000x20 domain, peak RSS with and without TF/SF =="
rss() { /usr/bin/time -l "$@" 2>&1 >/dev/null | awk '/maximum resident set size/ {printf "%.1f MiB", $1/1048576}'; }
cd "$WORK"
echo "point source: $(rss "$BIN" --2d-tmz --size x:4000,y:20 --time-steps 20 --use-pml --pml-size x:10,y:4 --point-source x:2000,y:10 --point-source-ez $COMMON)"
echo "TF/SF:        $(rss "$BIN" --2d-tmz --size x:4000,y:20 --time-steps 20 --use-pml --pml-size x:10,y:4 --use-tfsf --tfsf-size-left x:14,y:6 --tfsf-size-right x:14,y:6 --angle-teta 90 --angle-phi 0 --angle-psi 90 $COMMON)"
