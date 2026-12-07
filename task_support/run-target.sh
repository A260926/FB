#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
if [ ! -s resilient_scan_test.go ]; then
  echo 'missing required new regression file: resilient_scan_test.go' >&2
  exit 2
fi
list=$(mktemp)
trap 'rm -f "$list"' EXIT HUP INT TERM
go test -mod=readonly -list '^TestResilientScan' . > "$list"
if ! grep -E '^TestResilientScan[[:alnum:]_]*$' "$list"; then
  echo 'no target tests with prefix TestResilientScan' >&2
  exit 2
fi
go test -mod=readonly -race -run '^TestResilientScan' -count=1 -timeout=90s -v .
go test -mod=readonly -count=1 -timeout=90s ./...
