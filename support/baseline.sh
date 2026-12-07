#!/bin/sh
set -eu
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off
export GOCACHE="${GOCACHE:-${TMPDIR:-/tmp}/CHECK-go-build}"
export GOMODCACHE="${GOMODCACHE:-${TMPDIR:-/tmp}/CHECK-empty-modcache}"
go test -mod=readonly -count=1 -v ./...
