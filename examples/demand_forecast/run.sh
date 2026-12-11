#!/usr/bin/env bash
# Train the demand model on the full table and on a quarter of it, report CPU time.
# Usage: bash examples/demand_forecast/run.sh   (after building ./lightgbm in the repo root)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BIN="${LIGHTGBM_BIN:-$ROOT/lightgbm}"
WORK="${WORK_DIR:-$HERE/work}"
mkdir -p "$WORK"
cd "$WORK"

[ -f demand_full.csv ] || python3 "$HERE/gen_data.py" 160000 demand_full.csv
[ -f demand_quarter.csv ] || head -n 40000 demand_full.csv > demand_quarter.csv

for part in full quarter; do
  # convert to the binary dataset format once, so the timing below is training only
  [ -f "demand_$part.bin" ] || "$BIN" config="$HERE/train.conf" data="demand_$part.csv" \
      num_iterations=1 save_binary=true output_model=/dev/null > /dev/null
  [ -f "demand_$part.csv.bin" ] && mv "demand_$part.csv.bin" "demand_$part.bin"
  python3 - "$BIN" "$HERE/train.conf" "demand_$part.bin" "model_$part.txt" "$part" <<'EOF'
import resource, subprocess, sys
binp, conf, data, model, part = sys.argv[1:]
r0 = resource.getrusage(resource.RUSAGE_CHILDREN)
out = subprocess.run([binp, "config=" + conf, "data=" + data, "output_model=" + model],
                     capture_output=True, text=True, check=True).stdout
r1 = resource.getrusage(resource.RUSAGE_CHILDREN)
rows = next((l.split(":")[1].split(",")[0].strip() for l in out.splitlines()
             if "Number of data points" in l), "?")
bins = next((l.split()[-1] for l in out.splitlines() if "Total Bins" in l), "?")
cpu = (r1.ru_utime - r0.ru_utime) + (r1.ru_stime - r0.ru_stime)
print("%-8s rows=%-7s total_bins=%-6s train_cpu=%.2fs" % (part, rows, bins, cpu))
EOF
done
