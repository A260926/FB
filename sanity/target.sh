#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
[[ -s completion.go && -s completion_target_test.go && -s examples/completion/main.go ]]
log=$(mktemp);trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestCompletion(Prefixes|Nullable|Callbacks|Unsupported)$' | tee "$log"
for group in Prefixes Nullable Callbacks Unsupported;do grep -Eq -- "--- PASS: TestCompletion${group} " "$log";! grep -Eq -- "--- SKIP: TestCompletion${group} " "$log";done
go run ./sanity/consumer
go run ./examples/completion | grep -Fx 'COMPLETION_EXAMPLE_OK'
