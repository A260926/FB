#!/usr/bin/env bash
# Full verification pipeline for the Mesh2D explicit-contour task.
# Run from the repository root:  bash task/run_all.sh
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
OUT="$ROOT/task/out"
mkdir -p "$OUT"

CXX="${CXX:-c++}"
PY="${PYTHON:-python3}"
STD="-std=c++11"
WARN="-Wall -Wextra"
SRC="src/Mesh2D.cpp src/OnePole.cpp src/Stk.cpp"

echo "== [1/5] original baseline probe (legacy behavior) =="
bash task_baseline/baseline.sh

echo "== [2/5] build API smoke test =="
$CXX $STD -O2 $WARN -Iinclude task/api_smoke.cpp $SRC -o "$OUT/api_smoke"

echo "== [3/5] build drum demo =="
$CXX $STD -O2 $WARN -Iinclude task/drum_demo.cpp $SRC -o "$OUT/drum_demo"

echo "== [4/5] run API smoke + drum demo =="
"$OUT/api_smoke" 2>/dev/null
"$OUT/drum_demo" "$OUT"

echo "== [5/5] independent cell-by-cell reference + comparison =="
PYTHONDONTWRITEBYTECODE=1 "$PY" task/ref_mesh.py "$OUT"
PYTHONDONTWRITEBYTECODE=1 "$PY" task/compare.py "$OUT"

echo
echo "ALL_TASK_CHECKS_OK"
echo "Evidence: $OUT/EVIDENCE.md"
