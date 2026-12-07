#!/bin/bash
set -euo pipefail
mode=${1:?mode required}
go test -count=1 -timeout=45s ./...
node task_support/run-process.mjs 45 go run ./task_support/probe baseline
if [[ $mode == target ]]; then
  node task_support/run-process.mjs 45 go run ./task_support/probe target
  test -s examples/import_batch/main.go
  mkdir -p out
  rm -f out/demo.json out/demo.log
  node task_support/run-process.mjs 45 go run ./examples/import_batch out/demo.json >out/demo.log
  cat out/demo.log
  test -s out/demo.json
  node task_support/check-demo.mjs out/demo.json
fi
