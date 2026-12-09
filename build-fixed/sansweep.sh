#!/bin/sh
# ASan+UBSan sweep: every run must exit 0 and print no sanitizer diagnostics.
SAN=./lulesh2.0.san
LOG=$TMPDIR/san.$$
fail=0
for s in 8 10 12 16; do
 for combo in "-r 1 -c 1" "-r 11 -b 2 -c 3" "-r 40 -b 2 -c 3" "-r 64 -b 3 -c 2" "-r 200 -b 4 -c 2" "-r 200 -b 5 -c 4"; do
  $SAN -s $s $combo -i 15 > "$LOG" 2>&1
  rc=$?
  if [ $rc -ne 0 ] || grep -qE "runtime error|AddressSanitizer|UndefinedBehaviorSanitizer" "$LOG"; then
     echo "SAN-FAIL s=$s $combo rc=$rc"; grep -E "runtime error|Sanitizer" "$LOG" | head -3; fail=1
  fi
 done
done
# full-length (no -i cap) run on a heavy config
$SAN -s 12 -r 11 -c 2 > "$LOG" 2>&1
rc=$?
grep -qE "runtime error|AddressSanitizer|UndefinedBehaviorSanitizer" "$LOG" && { echo SAN-FAIL-full; head -3 "$LOG"; fail=1; }
echo "full-run its=$(grep 'Iteration count' "$LOG" | awk '{print $NF}') rc=$rc"
rm -f "$LOG"
echo "SAN-SWEEP: $([ $fail -eq 0 ] && echo ALL-CLEAN || echo FAILURES)"
