#!/bin/bash
# Run all tm regression decks; truncate logs of the two pre-existing pathological
# hydration decks (they intentionally exhaust the 1e8 iteration cap and continue).
set -u
R=/Volumes/UserFBWorkspace/questions/FS95C2B50C4D46U70598R121161B08EEE0/attempts/20261210T233431910981Z/repo
EXE="$1"
OUT="$R/runwork/regtest3"
rm -rf "$OUT"
mkdir -p "$OUT"
fail=0
total=0
for infile in "$R"/tests/regression/tm/*.in; do
    total=$((total+1))
    base=$(basename "$infile" .in)
    wd="$OUT/$base"
    mkdir -p "$wd"
    cp "$infile" "$wd/"
    case "$base" in
        hydratingConcreteMat03|hydratingConcreteMat04)
            # keep only the tail: these decks log ~1e8 stalled Newton lines
            (cd "$wd" && set -o pipefail && "$EXE" -f "$base.in" 2>&1 | tail -c 400000 > run.log)
            rc=${PIPESTATUS[0]:-$?}
            ;;
        *)
            (cd "$wd" && "$EXE" -f "$base.in" > run.log 2>&1)
            rc=$?
            ;;
    esac
    checks=$(grep -c "Check failed" "$wd/run.log" 2>/dev/null || true)
    if [ "$rc" -ne 0 ] || [ "${checks:-0}" != "0" ]; then
        fail=$((fail+1))
        echo "FAIL $base rc=$rc checkfail=$checks"
    fi
done
echo "ran=$total failed=$fail"
