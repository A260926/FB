#!/bin/sh
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOENV=off
export GOCACHE="$work/cache" GOPATH="$work/gopath"
case "${1:-baseline}" in
 baseline)
  go test -mod=readonly -count=1 ./...
  go test -mod=readonly -run '^TestSeed' -count=1 -v .
  go run -mod=readonly ./support/observe
  ;;
 target)
  go test -mod=readonly -race -count=1 ./...
  go test -mod=readonly -run '^TestEscapedPath(Matching|Mount)$' -count=1 -v . > "$work/target.log"
  cat "$work/target.log"
  grep -q '^--- PASS: TestEscapedPathMatching ' "$work/target.log"
  grep -q '^--- PASS: TestEscapedPathMount ' "$work/target.log"
  ;;
 *) exit 2;;
esac
