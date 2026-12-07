#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -s runtime_components.go && -s component_target_test.go && -s examples/components/main.go ]]
log=$(mktemp);trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestComponent(Recursion|Slots|Scope|Compatibility)$' | tee "$log"
for group in Recursion Slots Scope Compatibility;do grep -Eq -- "--- PASS: TestComponent${group} " "$log";! grep -Eq -- "--- SKIP: TestComponent${group} " "$log";done
go run ./sanity/consumer
go run ./examples/components | grep -Fx 'AMBER_COMPONENT_EXAMPLE=ok'
