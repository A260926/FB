#!/bin/sh
# Run the full offline test suite (Go + JavaScript).
set -eu
cd "$(dirname "$0")/.."
export GOTELEMETRY=off GOTOOLCHAIN=local
GOCACHE="$TMPDIR/gocache"
export GOCACHE
go vet ./...
go test ./...
node web/js/state_test.mjs
node web/js/geometry_test.mjs
node web/js/editor_test.mjs
node web/js/playback_test.mjs
node web/js/solve_flow_test.mjs
echo "ALL_TESTS_OK"
