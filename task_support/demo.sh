#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test -s examples/batch-catalog/main.go
rm -f out/batch.json
go run -race ./cmd/batch-consumer
test -s out/batch.json
grep -q '"checks": "passed"' out/batch.json
grep -q '"query_batches": 1' out/batch.json
grep -q '"thunk_batches": 1' out/batch.json
go run -race ./examples/batch-catalog
