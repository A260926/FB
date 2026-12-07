#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -s vm/source_session.go && -s vm/source_session_test.go && -s examples/source-session/main.go ]]
log=$(mktemp)
trap 'rm -f "$log"' EXIT
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go test -count=1 -v ./vm -run '^TestSourceSession(Stops|Bindings|Control|Compatibility)$' | tee "$log"
for name in Stops Bindings Control Compatibility; do
 grep -Eq -- "--- PASS: TestSourceSession${name} " "$log"
 ! grep -Eq -- "--- SKIP: TestSourceSession${name} " "$log"
done
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go run ./sanity/session-consumer | grep -Fx 'SOURCE_SESSION_CONSUMER=ok'
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off go run ./examples/source-session | grep -Fx 'SOURCE_SESSION_RESULT=12'
