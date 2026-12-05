#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOWORK=off GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="${TMPDIR:-/tmp}/runtime-case_c6625379-go-build"
exec go test -count=1 -v ./support -run '^TestBaselineBaseline$'
