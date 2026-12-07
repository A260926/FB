#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="$PWD/support/.gocache" GOMODCACHE="$PWD/support/.gomodcache"
go run ./support/baseline
