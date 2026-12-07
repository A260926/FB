#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
[[ -s binding.go && -s binding_target_test.go && -s examples/binding/main.go ]]
log=$(mktemp);trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestBinding(Identity|Composition|Formats|Isolation)$' | tee "$log"
for group in Identity Composition Formats Isolation;do grep -Eq -- "--- PASS: TestBinding${group} " "$log";! grep -Eq -- "--- SKIP: TestBinding${group} " "$log";done
go run ./sanity/consumer
go run ./examples/binding | grep -Fx 'BINDING_EXAMPLE_OK'
