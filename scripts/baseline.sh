#!/bin/sh
set -eu
build_root=$(mktemp -d)
trap 'rm -rf "$build_root"' EXIT HUP INT TERM
export GOCACHE="$build_root/build" GOMODCACHE="$build_root/mod"
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOFLAGS=-buildvcs=false
go run ./cmd/baseline-support
go run -tags goji_router_simple ./cmd/baseline-support
