#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
env GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off GOMAXPROCS=4 go run ./task_support
