#!/bin/sh
set -eu
log=$(mktemp)
trap 'rm -f "$log"' EXIT
set +e
go test -mod=vendor -count=1 -v . -run '^TestDatagramTransport' >"$log" 2>&1
status=$?
set -e
cat "$log"
[ "$status" -eq 0 ]
grep -q '^=== RUN   TestDatagramTransport' "$log"
! grep -q '^--- SKIP: TestDatagramTransport' "$log"
