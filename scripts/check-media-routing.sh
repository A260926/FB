#!/bin/sh
set -eu
build_root=$(mktemp -d)
trap 'rm -rf "$build_root"' EXIT HUP INT TERM
export GOCACHE="$build_root/build" GOMODCACHE="$build_root/mod"
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOFLAGS=-buildvcs=false
test -s media_routes_test.go
for name in TestMediaDispatch TestMediaRouteOwnership TestMediaFailures; do
 out=$(go test -count=1 -v -run "^$name$" .) || { printf '%s\n' "$out"; exit 1; }
 printf '%s\n' "$out"
 printf '%s\n' "$out" | grep -F -- "--- PASS: $name (" >/dev/null
 if printf '%s\n' "$out" | grep -E -- '--- SKIP:|\[no test files\]|no tests to run' >/dev/null; then exit 1; fi
done
