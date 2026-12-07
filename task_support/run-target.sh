#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
test -s libwebsocketd/process_protocol_test.go || { echo "missing target test file: libwebsocketd/process_protocol_test.go" >&2; exit 1; }
targets=$(go test -mod=vendor -list '^TestProcessProtocol' ./libwebsocketd)
printf '%s\n' "$targets" | grep -q '^TestProcessProtocol' || { echo "no TestProcessProtocol tests in ./libwebsocketd" >&2; exit 1; }
test -s internal/cliflags/process_protocol_test.go || { echo "missing target test file: internal/cliflags/process_protocol_test.go" >&2; exit 1; }
targets=$(go test -mod=vendor -list '^TestProcessProtocol' ./internal/cliflags)
printf '%s\n' "$targets" | grep -q '^TestProcessProtocol' || { echo "no TestProcessProtocol tests in ./internal/cliflags" >&2; exit 1; }
exec go test -mod=vendor -race -count=1 -timeout=90s -v -run '^TestProcessProtocol' ./libwebsocketd ./internal/cliflags
