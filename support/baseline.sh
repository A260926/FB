#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOWORK=off GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="${TMPDIR:-/tmp}/runtime-case_feaf933a-go-build"
exec go test -mod=vendor -count=1 -v ./support -run '^TestBaselineBaseline$'
