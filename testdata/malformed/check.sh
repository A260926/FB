#!/bin/sh
# Parse each damaged sample in its own test process, then walk NTUSER.DAT.
cd "$(dirname "$0")/../.." || exit 1
go test -c -o "${TMPDIR:-/tmp}/regparser.test.$$" . || exit 1
bin="${TMPDIR:-/tmp}/regparser.test.$$"
bad=0
for f in testdata/malformed/*.hive; do
  n=$(basename "$f")
  if "$bin" -test.run "TestDamagedHives/^${n}\$" -test.v > "$bin.log" 2>&1; then
    echo "ok    $n: $(grep -m1 'keys,' "$bin.log" | sed 's/^ *//')"
  else
    bad=$((bad + 1))
    echo "FAIL  $n: $(grep -m1 -E '^(panic|fatal error|runtime:)' "$bin.log")"
  fi
done
"$bin" -test.run 'TestNTUSERWalk$' -test.v 2>&1 | grep -E 'ReadAt|FAIL|unexpected'
rm -f "$bin" "$bin.log"
echo "$bad damaged sample(s) failed"
