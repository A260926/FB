#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOCACHE="${TMPDIR:-/tmp}/workbench-workbench-go-cache"
GOPROXY=off GOSUMDB=off go build ./...
if [[ $mode == target ]]; then
  test -s contract/negotiated_response_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  GOPROXY=off GOSUMDB=off go test ./contract -count=1 -v >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestNegotiation TestResponseTransaction TestErrorComposition; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
if [[ $mode == baseline ]]; then GOPROXY=off GOSUMDB=off go run ./task_support/baseline.go; fi
