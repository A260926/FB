#!/usr/bin/env bash
#
# mirror_check.sh — build the self-contained tg3_mirror_x showcase and run
# both the C-side verification (task_support/mirror_demo.c, 2400+ checks)
# and the independent stdlib-only Python reference checker
# (task_support/verify_mirror.py).
#
# Usage: bash task_support/mirror_check.sh [output_dir]
# Exit code is non-zero if any check fails.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

OUT="${1:-$REPO_ROOT/task_support/output}"
mkdir -p "$OUT"

CC_BIN="${CC:-cc}"
PY_BIN="${PYTHON:-python3}"

echo "[mirror_check] compiling task_support/mirror_demo.c + tiny_gltf_v3.c ..."
"$CC_BIN" -O2 -std=c11 -Wall -Wextra -I. \
    task_support/mirror_demo.c tiny_gltf_v3.c -lm \
    -o "$OUT/mirror_demo"

echo "[mirror_check] running showcase model build/write/readback + C checks ..."
"$OUT/mirror_demo" "$OUT"

echo "[mirror_check] running independent Python reference verifier ..."
"$PY_BIN" -I task_support/verify_mirror.py \
    "$OUT/source.glb" "$OUT/mirrored.glb" "$OUT/twice.glb"

echo "[mirror_check] ALL MIRROR CHECKS PASSED; artifacts in $OUT"
