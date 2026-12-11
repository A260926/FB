#!/bin/bash
# Run all tm regression decks; report check failures and nonzero exits.
set -u
R=/Volumes/UserFBWorkspace/questions/FS95C2B50C4D46U70598R121161B08EEE0/attempts/20261210T233431910981Z/repo
EXE="$1"
OUT="$R/runwork/regtest2"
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
    (cd "$wd" && "$EXE" -f "$base.in" > run.log 2>&1)
    rc=$?
    checks=$(grep -c "Check failed" "$wd/run.log" 2>/dev/null || true)
    errs=$(grep -E "^Total [0-9]+ error" "$wd/run.log" | grep -oE "[0-9]+ error" | head -1 || true)
    if [ "$rc" -ne 0 ] || [ "${checks:-0}" != "0" ]; then
        fail=$((fail+1))
        echo "FAIL $base rc=$rc checkfail=$checks $errs"
    fi
done
echo "ran=$total failed=$fail"
