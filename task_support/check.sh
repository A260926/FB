#!/bin/sh
set -eu
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
case "${1:-}" in
 baseline) go test -mod=vendor -race -count=1 -timeout=60s -v . ;;
 target)
  test -f async_completion_test.go || { echo 'missing async_completion_test.go' >&2; exit 2; }
  listed=$(go test -mod=vendor -list '^TestAsyncCompletion' .)
  printf '%s\n' "$listed" | grep -Eq '^TestAsyncCompletion[^[:space:]]*$' || { echo 'no TestAsyncCompletion tests' >&2; exit 3; }
  go test -mod=vendor -race -count=1 -timeout=60s -v .
  ;;
 *) echo 'use baseline or target' >&2; exit 2 ;;
esac
