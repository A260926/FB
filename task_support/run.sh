#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOWORK=off
export GOFLAGS=-mod=mod
export GOCACHE="${RUNTIME_GOCACHE:-${TMPDIR:-/tmp}/runtime-case_faf4b027-go-cache}"
go build .
if [[ $mode == target ]]; then
  test -s task_support/target_test.go
  output_log=$(mktemp "${TMPDIR:-/tmp}/pongo2-target.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -race -count=1 -v ./task_support -run '^(TestDynamicLayoutChain|TestDynamicLayoutIsolation|TestDynamicLayoutErrors)$' >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestDynamicLayoutChain TestDynamicLayoutIsolation TestDynamicLayoutErrors; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go run ./support/baseline "$mode"
go test . -count=1
