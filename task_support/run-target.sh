#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
if [ ! -s shared_process_test.go ]; then
  echo 'missing required new regression file: shared_process_test.go' >&2
  exit 2
fi
list=$(mktemp)
trap 'rm -f "$list"' EXIT HUP INT TERM
go test -mod=readonly -list '^TestSharedLog' . > "$list"
if ! grep -E '^TestSharedLog[[:alnum:]_]*$' "$list"; then
  echo 'no target tests with prefix TestSharedLog' >&2
  exit 2
fi
go test -mod=readonly -race -run '^TestSharedLog' -count=1 -timeout=90s -v .
go test -mod=readonly -count=1 -timeout=90s ./...
