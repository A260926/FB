#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -s continuation.go && -s continuation_target_test.go && -s examples/continuation/main.go ]]
log=$(mktemp);trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestContinuation(Yield|Protected|Errors|Compatibility)$' | tee "$log"
for group in Yield Protected Errors Compatibility;do grep -Eq -- "--- PASS: TestContinuation${group} " "$log";! grep -Eq -- "--- SKIP: TestContinuation${group} " "$log";done
go run ./sanity/consumer
go run ./examples/continuation | grep -Fx 'LUA_CONTINUATION_EXAMPLE_OK'
