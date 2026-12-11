#!/usr/bin/env bash
# Builds benchmark/parse_report and runs it on generated scripts of growing
# size: mini_js files with a missing semicolon on every other line, and
# left-recursive monkey programs without errors.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/build/parse_report}"
mkdir -p "$OUT"
c++ -std=c++17 -O2 -DNDEBUG -I"$ROOT" "$ROOT/benchmark/parse_report.cc" -o "$OUT/parse_report"
for n in 4000 8000 16000; do
  python3 - "$n" > "$OUT/script_$n.js" <<'PY'
import sys
n = int(sys.argv[1])
print("\n".join("let a%d = b + %d" % (i, i) + ("" if i % 2 else ";") for i in range(n)))
PY
  python3 - "$n" > "$OUT/program_$n.monkey" <<'PY'
import sys
n = int(sys.argv[1])
print("\n".join("let v%d = a%d + b * (c - %d) / f(x, y[%d]) && !z || q == %d;" % (i, i, i, i, i) for i in range(n)))
PY
done
for n in 4000 8000 16000; do
  "$OUT/parse_report" "$ROOT/grammar/mini_js.peg" "$OUT/script_$n.js"
done
for n in 4000 8000 16000; do
  "$OUT/parse_report" "$ROOT/grammar/monkey_left_recursive.peg" "$OUT/program_$n.monkey" --no-packrat
done
