#!/usr/bin/env bash
# Build the headless libpd verification probe and run the vline~ timing
# matrix.  Usage: run_matrix.sh <outdir> [analyze]
#   outdir   directory for CSV/JSON/log outputs (default task_verify/out/matrix)
#   analyze  if "noanalyze", skip the Python analysis step
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

OUT="${1:-task_verify/out/matrix}"
DO_ANALYZE="${2:-analyze}"
mkdir -p "$OUT"

echo "== building libpd =="
make -j2 -C libpd >/dev/null

echo "== generating patches =="
python3 -I task_verify/gen_patches.py task_verify/patches >/dev/null

echo "== building probe =="
cc -DPD -DUSEAPI_DUMMY -DPD_INTERNAL -DHAVE_UNISTD_H -DPDINSTANCE \
   -DHAVE_ALLOCA_H -DHAVE_LIBDL -DHAVE_MACHINE_ENDIAN_H -D_DARWIN_C_SOURCE \
   -I src -I task_verify -c task_verify/tap_tilde.c -o task_verify/tap_tilde.o
cc -Isrc -Itask_verify -c task_verify/verify_probe.c -o task_verify/verify_probe.o
cc task_verify/verify_probe.o task_verify/tap_tilde.o libpd/libpd.a \
   -lm -lpthread -o task_verify/verify_probe

# name:patch:rebuild-spec
CONFIGS=(
  "normal:cmp_normal.pd:128,1,1,0"
  "ovl256_o4:cmp_ovl256_o4.pd:512,4,1,0"
  "ovl512_o4:cmp_ovl512_o4.pd:1024,4,1,0"
  "ovl1024_o4:cmp_ovl1024_o4.pd:512,4,1,0"
  "ovl1024_o2:cmp_ovl1024_o2.pd:1024,4,1,0"
  "blk1024_o1:cmp_blk1024_o1.pd:2048,1,1,0"
  "up2:cmp_up2.pd:1024,1,4,0"
  "down2:cmp_down2.pd:1024,1,0.25,0"
)

for cfg in "${CONFIGS[@]}"; do
  name="${cfg%%:*}"
  rest="${cfg#*:}"
  patch="${rest%%:*}"
  spec="${rest#*:}"
  echo "== run $name ($patch rebuild $spec) =="
  task_verify/verify_probe task_verify/patches "$patch" "$OUT/$name" "$spec" \
      >"$OUT/$name.stdout" 2>"$OUT/$name.log" || {
        echo "PROBE FAILED for $name; see $OUT/$name.log"; tail -20 "$OUT/$name.log"; exit 1;
      }
  if [ "$DO_ANALYZE" = "analyze" ]; then
    python3 -I task_verify/analyze.py "$OUT/$name" --json "$OUT/$name.json" \
        >"$OUT/$name.analysis" 2>&1 || {
          echo "ANALYZE FAILED for $name"; cat "$OUT/$name.analysis"; exit 1;
        }
    grep -E "^==|MAX abs|max intra|tapA vs dac|repeated host" "$OUT/$name.analysis" || true
  fi
done
echo "MATRIX DONE -> $OUT"
