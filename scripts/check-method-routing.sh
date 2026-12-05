#!/bin/sh
set -eu
build_root=$(mktemp -d)
trap 'rm -rf "$build_root"' EXIT HUP INT TERM
export GOCACHE="$build_root/build" GOMODCACHE="$build_root/mod"
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOFLAGS=-buildvcs=false
test -s method_probe_test.go
for mode in trie simple; do
 for name in TestMethodDiscovery TestAutomaticMethodResponses TestMethodMiddlewareScope; do
  if [ "$mode" = simple ]; then
   out=$(go test -count=1 -tags goji_router_simple -v -run "^$name$" .) || { printf '%s\n' "$out"; exit 1; }
  else
   out=$(go test -count=1 -v -run "^$name$" .) || { printf '%s\n' "$out"; exit 1; }
  fi
  printf '%s\n' "$out"
  printf '%s\n' "$out" | grep -F -- "--- PASS: $name (" >/dev/null
  if printf '%s\n' "$out" | grep -E -- '--- SKIP:|\[no test files\]|no tests to run' >/dev/null; then exit 1; fi
 done
done
