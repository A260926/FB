#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -s oneof_target_test.go && -s examples/oneof/main.go ]]
log=$(mktemp);trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestOneOf(Schema|Literals|Variables|Introspection)$' | tee "$log"
for group in Schema Literals Variables Introspection;do grep -Eq -- "--- PASS: TestOneOf${group} " "$log";! grep -Eq -- "--- SKIP: TestOneOf${group} " "$log";done
go run ./sanity/consumer
go run ./examples/oneof | grep -Fx 'ONEOF_EXAMPLE_OK'
