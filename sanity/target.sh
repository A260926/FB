#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
[[ -s field_path.go && -s field_path_target_test.go && -s examples/field-path/main.go ]]
log=$(mktemp);trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestFieldPath(Selectors|Contexts|Errors|Compatibility)$' | tee "$log"
for group in Selectors Contexts Errors Compatibility;do grep -Eq -- "--- PASS: TestFieldPath${group} " "$log";! grep -Eq -- "--- SKIP: TestFieldPath${group} " "$log";done
go run ./sanity/consumer
go run ./examples/field-path | grep -Fx 'FIELD_PATH_EXAMPLE_OK'
