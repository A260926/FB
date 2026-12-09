#!/bin/sh
# Usage: verify.sh <binary>
# Compares many (size, regions, balance, cost, iter-cap) combos against the
# single-region reference for the same mesh. Region layout is bookkeeping,
# so iteration count must match exactly and origin energy / symmetry must
# match within tolerance.
BIN="$1"
TMPF="$TMPDIR/lulesh-verify.$$"
trap 'rm -f "$TMPF"' EXIT

run() {
  "$BIN" "$@" > "$TMPF" 2>&1 || { echo "RUN-FAIL $*"; cat "$TMPF"; return 1; }
  ITS=$(grep "Iteration count"     "$TMPF" | awk '{print $NF}')
  ENG=$(grep "Final Origin Energy" "$TMPF" | awk '{print $NF}')
  MRD=$(grep "MaxRelDiff"          "$TMPF" | awk '{print $NF}')
}

fail=0
for s in 8 10 12 16 20; do
  run -s $s -r 1
  ref_its=$ITS; ref_eng=$ENG
  echo "ref  s=$s r=1           -> its=$ref_its eng=$ref_eng mrd=$MRD"
  for combo in "-r 2 -b 1 -c 1" "-r 3 -b 1 -c 1" "-r 7 -b 1 -c 2" "-r 11 -b 1 -c 1" \
               "-r 11 -b 2 -c 3" "-r 11 -b 4 -c 2" "-r 27 -b 1 -c 1" "-r 40 -b 2 -c 3" \
               "-r 64 -b 3 -c 2" "-r 100 -b 4 -c 3" "-r 200 -b 4 -c 2" "-r 200 -b 5 -c 4"; do
    run -s $s $combo
    rel=$(awk -v a="$ENG" -v b="$ref_eng" 'BEGIN{printf "%.3e", (a-b)/b}')
    ok1="ok"; [ "$ITS" != "$ref_its" ] && ok1="STEPS-DIFF" && fail=1
    ok2=$(awk -v r="$rel" 'BEGIN{print ((r<0?-r:r) <= 2e-6)?"ok":"ENERGY-DIFF"}')
    [ "$ok2" != "ok" ] && fail=1
    ok3=$(awk -v m="$MRD" 'BEGIN{print (m <= 1e-8)?"ok":"SYMM-DIFF"}')
    [ "$ok3" != "ok" ] && fail=1
    printf "     s=%-2s %-16s -> its=%-4s eng=%-13s rel=%-9s mrd=%-9s %s %s %s\n" \
      "$s" "$combo" "$ITS" "$ENG" "$rel" "$MRD" "$ok1" "$ok2" "$ok3"
  done
done

# fixed iteration caps, including long runs
for s in 10 16; do
  run -s $s -r 1 -i 500
  ref_its=$ITS; ref_eng=$ENG
  for combo in "-r 11 -b 1 -c 1 -i 500" "-r 40 -b 2 -c 3 -i 500" "-r 200 -b 4 -c 2 -i 500"; do
    run -s $s $combo
    rel=$(awk -v a="$ENG" -v b="$ref_eng" 'BEGIN{printf "%.3e", (a-b)/b}')
    ok1="ok"; [ "$ITS" != "$ref_its" ] && ok1="STEPS-DIFF" && fail=1
    ok2=$(awk -v r="$rel" 'BEGIN{print ((r<0?-r:r) <= 2e-6)?"ok":"ENERGY-DIFF"}')
    [ "$ok2" != "ok" ] && fail=1
    ok3=$(awk -v m="$MRD" 'BEGIN{print (m <= 1e-8)?"ok":"SYMM-DIFF"}')
    [ "$ok3" != "ok" ] && fail=1
    printf "     s=%-2s %-22s -> its=%-4s eng=%-13s rel=%-9s mrd=%-9s %s %s %s\n" \
      "$s" "$combo" "$ITS" "$ENG" "$rel" "$MRD" "$ok1" "$ok2" "$ok3"
  done
done

echo "RESULT: $([ $fail -eq 0 ] && echo ALL-PASS || echo FAILURES)"
exit $fail
