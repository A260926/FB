#!/usr/bin/env bash
# Reproduce the vline~/block~ host-time alignment verification headlessly.
# Builds libpd, the test harness, generates patches, captures every config and
# runs the sample-level assertion suite.
set -euo pipefail
cd "$(dirname "$0")/.."

echo "== building libpd =="
make -C libpd >/dev/null

echo "== generating patches =="
python3 -I task_vline/gen_patches.py

echo "== building harness =="
cc -Isrc task_vline/harness.c libpd/libpd.a -lm -pthread -o "$TMPDIR/vline_harness"

mkdir -p task_vline/results
for c in plain identity ov2 ov4 big up2 down2 ov4_rebuild nested; do
    "$TMPDIR/vline_harness" task_vline/patches "$c.pd" \
        "task_vline/results/$c.txt" >/dev/null 2>"task_vline/results/$c.err"
done

echo "== running assertions =="
python3 -I task_vline/analyze.py

echo "== bit-exact check vs stock Pd (ordinary chain) =="
bash task_vline/verify_bitlevel.sh
