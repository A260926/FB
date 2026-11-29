#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOFLAGS=-mod=vendor
cache_dir=$(mktemp -d)
export GOCACHE="$cache_dir/build" GOMODCACHE="$cache_dir/mod"
trap 'rm -rf "$cache_dir"' EXIT
go build ./obj ./arch
if [[ $mode == target ]]; then
  test -s obj/writeaudit_contract_test.go
  output_log=$(mktemp)
  trap 'rm -f "${output_log:-}"; rm -rf "$cache_dir"' EXIT
  set +e
  go test -count=1 -v ./obj -run '^(TestWriteIdentity|TestWriteIntervals|TestWriteMapping|TestWriteFailures)$' >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestWriteIdentity TestWriteIntervals TestWriteMapping TestWriteFailures; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
  find obj -maxdepth 1 -name 'writeaudit*.go' ! -name '*_test.go' -size +0c | grep -q .
  go run ./task_support/probe | tee "$output_log"
  grep -qx 'WRITE_API_OK writes=0 conflicts=0' "$output_log"
  test -s examples/writeaudit/main.go
  go run ./examples/writeaudit >"$output_log"
  cat "$output_log"
  grep -qx 'WRITE_AUDIT_DEMO_OK' "$output_log"
fi
go run ./task_support/baseline
