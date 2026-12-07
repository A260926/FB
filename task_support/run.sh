#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOFLAGS=-mod=readonly
export GOCACHE="${TMPDIR:-/tmp}/workbench-go-cache"
if [[ $mode == target ]]; then test -s cmd/nested-form-demo/main.go; fi
if [[ $mode == target ]]; then
  test -s nested_binding_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -count=1 -v -run '^(TestNestedAddressing|TestNestedDiagnostics|TestNestedRequests)$' . >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestNestedAddressing TestNestedDiagnostics TestNestedRequests; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
if [[ $mode == target ]]; then go run ./cmd/nested-form-demo; else go test -count=1 -v -run '^TestExisting' .; fi
