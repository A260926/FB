#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOPROXY=off GOSUMDB=off GOFLAGS=-mod=vendor
export GOCACHE="${TMPDIR:-/tmp}/workbench-go-build"
mod_cache=$(mktemp -d)
trap 'rm -rf "$mod_cache"' EXIT
export GOMODCACHE="$mod_cache"
test -s vendor/modules.txt
test -s vendor/github.com/emersion/go-message/go.mod || test -s vendor/github.com/emersion/go-message/entity.go
go list -mod=vendor -deps ./... >/dev/null
go build -mod=vendor ./...
echo 'OFFLINE_VENDOR_BUILD_OK'
