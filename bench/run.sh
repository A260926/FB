#!/usr/bin/env bash
# Map fragmented scaffolds of growing size and print CPU time per run.
# usage: bench/run.sh [minimap2 binary]   (run from the repository root)
set -euo pipefail
MM=${1:-./minimap2}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
for n in 10000 20000 40000; do
  python3 bench/make_scaffold.py "$TMP/s$n" "$n"
  /usr/bin/time -p "$MM" -t1 -x map-ont --no-long-join "$TMP/s$n/ref.fa" "$TMP/s$n/scaffold.fa" \
    > "$TMP/s$n/out.paf" 2> "$TMP/s$n/err.txt"
  printf 'pieces=%-6d hits=%-6d %s\n' "$n" "$(wc -l < "$TMP/s$n/out.paf")" \
    "$(grep -E '^(user|sys)' "$TMP/s$n/err.txt" | tr '\n' ' ')"
done
