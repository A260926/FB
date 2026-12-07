#!/bin/sh
set -eu
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
build=$(mktemp -d "${TMPDIR:-/tmp}/mp4ff-interleave.XXXXXX")
trap 'rm -rf "$build"' EXIT HUP INT TERM
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOCACHE="$build/cache" GOMODCACHE="$build/mod"
go test -count=1 -v ./task_support
if [ "$mode" = target ]; then
  test -f mp4/presentation_index_test.go
  go test -count=1 -v ./mp4 -run '^TestPresentationIndex' > "$build/target.log" 2>&1 || { cat "$build/target.log"; exit 1; }
  cat "$build/target.log"
  for name in Timing Layout Reject; do
    grep -q -- "^--- PASS: TestPresentationIndex${name} " "$build/target.log"
  done
fi
