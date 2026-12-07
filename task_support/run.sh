#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off
export GOCACHE="${TMPDIR:-/tmp}/workbench-workbench-go-cache"
export GOMODCACHE="${TMPDIR:-/tmp}/workbench-workbench-empty-modules"
go test -run '^$' ./...
if [[ $mode == target ]]; then
  test -s concurrent_cycle_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -race -count=1 -v -timeout 30s ./... -run '^(TestConcurrentCycles|TestAttemptRetirement|TestScopeCycleIsolation)$' >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestConcurrentCycles TestAttemptRetirement TestScopeCycleIsolation; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -race -count=1 -v -timeout 20s ./task_support/baseline
