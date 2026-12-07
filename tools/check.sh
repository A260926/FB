#!/bin/sh
set -eu
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
if [ -z "${GOCACHE:-}" ]; then
 GOCACHE=$(mktemp -d "${TMPDIR:-/tmp}/raymond-build-XXXXXX")
 export GOCACHE
 trap 'rm -rf "$GOCACHE"' EXIT HUP INT TERM
fi
mode=${1:-baseline}
case "$mode" in
 baseline)
  go test -count=1 ./...
  go test -count=1 -v -run '^TestExisting' .
  ;;
 target)
  test -s attempt_test.go || { echo 'Missing attempt_test.go' >&2; exit 1; }
  for name in TestAttemptRecovery TestAttemptFailureOrigin TestAttemptNestedScope; do
   go test -list "^${name}$" . | grep -qx "$name" || { echo "Missing $name" >&2; exit 1; }
  done
  go test -count=1 ./...
  go test -race -count=1 -v -run '^TestAttempt(Recovery|FailureOrigin|NestedScope)$' .
  ;;
 *) echo 'Use baseline or target' >&2; exit 2 ;;
esac
