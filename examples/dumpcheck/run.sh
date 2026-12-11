#!/bin/sh
# Parse every sample in testdata/ one file at a time and report the outcome.
cd "$(dirname "$0")/../.." || exit 1
tmp=$(mktemp -d) || exit 1
go build -o "$tmp/dumpcheck" ./examples/dumpcheck || exit 1
for f in examples/dumpcheck/testdata/*.evtx; do
	"$tmp/dumpcheck" "$f" >/dev/null 2>"$tmp/err"
	rc=$?
	grep -E 'events=|^panic:|^fatal error:' "$tmp/err" | head -n 2
	[ $rc -ne 0 ] && echo "$f: exit status $rc"
done
rm -rf "$tmp"
