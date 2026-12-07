#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
cache_dir=$(mktemp -d "${TMPDIR:-/tmp}/workbench-go-cache.XXXXXX")
trap 'rm -rf "$cache_dir"' EXIT HUP INT TERM
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOCACHE="$cache_dir" go test -mod=vendor -count=1 -timeout=30s -v ./baselinechecks
