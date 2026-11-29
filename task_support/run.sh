#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
mkdir -p .task-build
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE=${TASK_GOCACHE:-$PWD/.task-build/gocache}
export GOMODCACHE=$PWD/.task-build/modcache
go build . ./vorbis
if [[ $mode == target ]]; then
  test -s recovery_contract_test.go
  test -s recovery.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test . -run '^(TestRecoveryPCM|TestRecoveryPages|TestRecoveryBounds)$' -count=1 -v >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestRecoveryPCM TestRecoveryPages TestRecoveryBounds; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
  go run ./task_support/apiprobe
  go test . -run '^ExampleNewRecoveringReader$' -count=1 -v > "$output_log" 2>&1
  cat "$output_log"
  grep -Eq '^--- PASS: ExampleNewRecoveringReader ' "$output_log"
  if grep -Eq '^--- (SKIP|FAIL): ExampleNewRecoveringReader ' "$output_log"; then exit 4; fi
fi
go run ./task_support/baseline
go test . ./vorbis -count=1
