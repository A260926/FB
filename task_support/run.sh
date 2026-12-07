#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
bash task_support/run-checks.sh "$mode"
if [[ $mode == target ]]; then
 export GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
 export GOCACHE=${GOCACHE:-$(mktemp -d)}
 rm -rf out
 mkdir out
 go run ./task_support/consumer
 test -s out/pool-report.json
 test -s examples/pool/main.go
 go run ./examples/pool
fi
