#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
cache_root=$(mktemp -d "${TMPDIR:-/tmp}/melody-workbench-baseline.XXXXXX")
trap 'rm -rf "$cache_root"' EXIT
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off
export GOMODCACHE="$cache_root/mod" GOCACHE="$cache_root/build"
go version
go test -mod=vendor -race -count=1 -timeout=45s -run '^(TestBroadcast|TestSessionKeysConcurrent)$' -v .
