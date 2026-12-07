#!/bin/sh
set -eu
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go run ./cmd/taskconsumer
test -s task_defer_test.go
test -s cmd/taskdemo/main.go
log=$(mktemp)
trap 'rm -f "$log"' EXIT
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go test . -run '^TestTaskDefer' -count=1 -v > "$log" 2>&1
cat "$log"
grep -q '^--- PASS: TestTaskDefer' "$log"
if grep -q '^--- SKIP:' "$log"; then exit 1; fi
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go run ./cmd/taskdemo
