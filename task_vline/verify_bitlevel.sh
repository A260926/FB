#!/usr/bin/env bash
# Verify that an ordinary, non-overlapped vline~ patch keeps bit-identical
# sample output versus the stock Pd vline~ (src/d_ctl.c at git HEAD).
set -euo pipefail
cd "$(dirname "$0")/.."
work="$TMPDIR/vline_bitlevel"
rm -rf "$work"
mkdir -p "$work"

echo "== building comparison library with stock src/d_ctl.c =="
cp libpd/*.o "$work/"
git show HEAD:src/d_ctl.c > "$work/d_ctl_stock.c"
cc -DPD -DUSEAPI_DUMMY -DPD_INTERNAL -DHAVE_UNISTD_H -Isrc -DLIBPD_EXTRA \
   -DPDINSTANCE -DHAVE_ALLOCA_H -DHAVE_LIBDL -DHAVE_MACHINE_ENDIAN_H \
   -D_DARWIN_C_SOURCE -D_DARWIN_UNLIMITED_SELECT -DFD_SETSIZE=10240 \
   -fPIC -O2 -c "$work/d_ctl_stock.c" -o "$work/d_ctl.o"
ar rcs "$work/libpd_stock.a" "$work"/*.o
cc -Isrc task_vline/harness.c "$work/libpd_stock.a" -lm -pthread \
   -o "$work/harness_stock"
"$work/harness_stock" task_vline/patches plain.pd "$work/plain_stock.txt" \
   >/dev/null 2>&1

python3 -I - "$work/plain_stock.txt" task_vline/results/plain.txt <<'EOF'
import sys
def vals(p):
    out = []
    lines = open(p).read().splitlines()
    for i, l in enumerate(lines):
        if l.startswith("CAP "):
            out.extend(float(x) for x in lines[i + 1][1:].split())
    return out
stock, cur = vals(sys.argv[1]), vals(sys.argv[2])
assert len(stock) == len(cur), (len(stock), len(cur))
diffs = sum(1 for a, b in zip(stock, cur) if a != b)
print(f"stock={len(stock)} samples  current={len(cur)} samples  "
      f"bit-level differences={diffs}")
sys.exit(1 if diffs else 0)
EOF
echo "BIT-EXACT OK"
