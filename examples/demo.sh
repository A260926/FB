#!/usr/bin/env bash
# Decode the bundled sample archives (sizes and heap usage), then run the
# package test suite. FuzzReader in fuzz_test.go uses the same samples as
# its seed corpus.
cd "$(dirname "$0")/.." || exit 1
echo "== sample archives"
go test -count=1 -run '^TestTestdataArchives$' -v . 2>&1 | grep -E 'files=|^(ok|FAIL|---)'
echo "== package tests"
out="$(go test -count=1 . 2>&1)"
status=$?
printf '%s\n' "$out" | grep -E '^(--- FAIL|panic:|ok|FAIL)' | head -n 5
echo "go test exit status: $status"
exit 0
