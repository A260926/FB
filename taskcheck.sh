#!/bin/sh
set -eu
test -s extension/task_footnote_session_test.go
test -s cmd/taskdemo/main.go
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go run ./cmd/taskconsumer
log=$(mktemp)
trap 'rm -f "$log"' EXIT
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go test ./extension -run '^TestTaskFootnoteSession' -count=1 -v > "$log" 2>&1
cat "$log"
grep -q '^--- PASS: TestTaskFootnoteSession' "$log"
if grep -q '^--- SKIP:' "$log"; then exit 1; fi
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go run ./cmd/taskdemo
