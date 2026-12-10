#!/bin/bash
# Usage: bench.sh <spm_train_binary> <tag> <out_dir>
set -u
BIN="$1"; TAG="$2"; OUT="$3"
B="$TMPDIR/spmbench"
mkdir -p "$OUT"

run() {
  local corpus="$1" vsize="$2" rounds="$3"
  local times=()
  local prefix="$OUT/${TAG}_$(basename "$corpus" .txt)_v${vsize}"
  for i in $(seq 1 "$rounds"); do
    rm -f "${prefix}".model "${prefix}".vocab
    local t0 t1
    t0=$(python3 -c 'import time;print(time.monotonic())')
    "$BIN" --input="$corpus" --model_prefix="$prefix" \
           --model_type=bpe --vocab_size="$vsize" >/dev/null 2>&1
    local rc=$?
    t1=$(python3 -c 'import time;print(time.monotonic())')
    if [ $rc -ne 0 ]; then echo "RUN FAILED: $corpus vsize=$vsize rc=$rc"; return 1; fi
    times+=("$(python3 -c "print(f'{float(\"$t1\")-float(\"$t0\")):.3f}')")
  done
  # median + all runs
  python3 - "$corpus" "$vsize" "${times[@]}" <<'EOF'
import sys, statistics
corpus, vsize, *xs = sys.argv[1:]
xs = [float(x) for x in xs]
med = statistics.median(xs)
print(f"{sys.argv[1].split('/')[-1]:>24} v{vsize:<6} median={med:6.3f}s  runs={xs}")
EOF
}

echo "== $TAG ($BIN) =="
run "$B/corpus1_mix.txt"       6000 5
run "$B/corpus2_cjk_long.txt"  6000 5
run "$B/corpus3_latcyr.txt"    5000 5
