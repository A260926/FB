#!/usr/bin/env bash
# Builds the release binary and runs it on a few generated instances.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
make -s r BUILD_DIR=build MINISAT_LDFLAGS=-lz >/dev/null
BIN="$ROOT/build/release/bin/minisat"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/minisat-bench.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
run() {
    name=$1; shift
    python3 "$ROOT/tools/gen_cnf.py" "$@" > "$WORK/$name.cnf"
    echo "== $name ($*)"
    set +e
    "$BIN" -verb=1 "$WORK/$name.cnf" > "$WORK/$name.out" 2>&1
    rc=$?
    set -e
    grep -E 'Number of (variables|clauses)|Parse time|Simplification time|^conflicts|^CPU time|SATISFIABLE|INDETERMINATE' "$WORK/$name.out" | sed -e 's/^|  //' -e 's/ *|$//'
    echo "exit $rc"
}
run random3   r3    1 200 4.26
run colouring color 1 150 6 4
run cover     cover 7 2000 20 1500 300
