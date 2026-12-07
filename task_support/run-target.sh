#!/bin/sh
set -eu
test -s compression_contract_test.go || { echo "missing compression_contract_test.go" >&2; exit 2; }
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOFLAGS=-mod=vendor
export GOCACHE="${TMPDIR:-/tmp}/workbench-go-cache"
go test -list '^TestCompressionContract$' . | grep -qx TestCompressionContract
go test -count=1 -v -run '^TestExisting|^TestCompressionContract$' .
