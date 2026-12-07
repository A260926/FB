#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
workbench_cache=$(mktemp -d "${TMPDIR:-/tmp}/workbench-go-cache.XXXXXX")
trap 'rm -rf "$workbench_cache"' EXIT HUP INT TERM
export GOCACHE="$workbench_cache"
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off
go run ./cmd/baseline-support
go test -count=1 -v -run '^(TestMuxFind|TestTreeRegexMatchWholeParam|TestRoutesHidesMountStub|TestContext_Clone|TestRoutePattern)$' .
