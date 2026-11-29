#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
build_tmp=$(mktemp -d "${TMPDIR:-/tmp}/ln-baseline.XXXXXX")
trap 'rm -rf "$build_tmp"' EXIT
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOMAXPROCS=2
export GOFLAGS='-p=2 -mod=vendor'
export GOCACHE="$build_tmp/cache" GOMODCACHE="$build_tmp/mod" GOPATH="$build_tmp/path"
go test -count=1 -v ./ln -run '^TestBaseline$'
