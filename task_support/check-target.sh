#!/bin/sh
set -eu
log=$(mktemp)
trap 'rm -f "$log"' EXIT
set +e
go test -mod=vendor -count=1 -v . -run '^TestProxyDelegation' >"$log" 2>&1
status=$?
set -e
cat "$log"
[ "$status" -eq 0 ]
grep -q '^=== RUN   TestProxyDelegation' "$log"
! grep -q '^--- SKIP: TestProxyDelegation' "$log"
