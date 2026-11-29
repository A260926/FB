#!/bin/bash
set -euo pipefail
test -s pe/fuzz_layout.go
test -s pe/fuzz_layout_contract_test.go
test -s examples/layout-mutate/main.go
go run ./task_support/api_consumer
go build -o .task-build/layout-example ./examples/layout-mutate
example_dir=$(mktemp -d)
trap 'rm -rf "$example_dir"' EXIT
.task-build/layout-example "$example_dir/result.txt"
test -s "$example_dir/result.txt"
grep -qx 'layout_mutation_ok' "$example_dir/result.txt"
cat "$example_dir/result.txt"
go test ./pe -run '^(TestLayoutReferences|TestLayoutRelocations|TestLayoutFailures|FuzzLayoutMutation)$' -count=1 -v
