#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE=${TMPDIR:-/tmp}/workbench-stick-go-cache
if [[ $mode == target ]]; then
  test -s task_support/recursive_target_test.go
fi
output_log=$(mktemp)
trap 'rm -f "$output_log"' EXIT
set +e
go test -mod=vendor -race -count=1 -timeout=90s -v ./... >"$output_log" 2>&1
status=$?
set -e
cat "$output_log"
[[ $status == 0 ]] || exit "$status"
if [[ $mode == target ]]; then
  for group in TestRecursiveFilteredSequence TestRecursiveLoopFrames TestRecursiveRendering; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
fi

if [[ $mode == baseline ]]; then
  go run -mod=vendor ./task_support/gap
fi
