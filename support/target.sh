#!/bin/sh
set -eu
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off
export GOCACHE="${GOCACHE:-${TMPDIR:-/tmp}/CHECK-go-build}"
export GOMODCACHE="${GOMODCACHE:-${TMPDIR:-/tmp}/CHECK-empty-modcache}"
test -s optional_navigation_test.go
test -s examples/optional/main.go
sh support/baseline.sh
go run -mod=readonly ./examples/optional
