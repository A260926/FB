#!/usr/bin/env bash
# Compare the default graph builder with the low-memory (-m) builder.
# Usage: benchmark/build_modes.sh [scale] [degree]
set -u
cd "$(dirname "$0")/.."
SCALE=${1:-18}
DEG=${2:-16}
make -s SERIAL=1 converter || exit 1
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

measure() {  # label, then converter arguments
  local label=$1; shift
  local log="$OUT/time.log" rc
  if [ "$(uname)" = Darwin ]; then
    /usr/bin/time -l ./converter "$@" > "$OUT/run.log" 2> "$log"; rc=$?
    local rss=$(awk '/maximum resident set size/ {print $1}' "$log")
    local cpu=$(awk '/ real / {print $3 + $5}' "$log")
  else
    /usr/bin/time -v ./converter "$@" > "$OUT/run.log" 2> "$log"; rc=$?
    local rss=$(awk -F': ' '/Maximum resident/ {print $2 * 1024}' "$log")
    local cpu=$(awk -F': ' '/User time/ {u=$2} /System time/ {s=$2} END {print u + s}' "$log")
  fi
  printf '%-34s exit=%-4s cpu=%6ss  peak_rss=%6.1f MiB\n' "$label" "$rc" "$cpu" \
    "$(echo "${rss:-0}" | awk '{print $1 / 1048576}')"
  [ "$rc" -eq 0 ] || tail -n 1 "$OUT/run.log"
}

for gen in "-g $SCALE" "-u $SCALE"; do
  measure "default  $gen -k $DEG" $gen -k "$DEG" -b "$OUT/a.sg"
  measure "low-mem  $gen -k $DEG -m" $gen -k "$DEG" -m -b "$OUT/b.sg"
  cmp -s "$OUT/a.sg" "$OUT/b.sg" && echo "  outputs identical" || echo "  outputs differ"
done
measure "default  test/graphs/4.wel -w" -f test/graphs/4.wel -w -b "$OUT/a.wsg"
measure "low-mem  test/graphs/4.wel -w -m" -f test/graphs/4.wel -w -m -b "$OUT/b.wsg"
