#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOENV=off GOFLAGS=-mod=vendor GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE=${TMPDIR:-/tmp}/workbench-CHECK-go-cache
go build ./app ./cmd/agenda ./task_support/taskdemo
if [[ $mode == target ]]; then
  test -s app/suggestions_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -tags tasktarget -count=1 -v ./app ./consumer >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestSuggestionWindows TestSuggestionTravel TestSuggestionHTTP; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -count=1 -v -run '^TestAgendaBaseline$' ./app
if [[ $mode == target ]]; then
  rm -rf output
  test -s examples/suggestions/main.go
  example_dir=$(mktemp -d)
  trap 'rm -f "$output_log"; rm -rf "$example_dir"' EXIT
  go build -o "$example_dir/suggestions" ./examples/suggestions
  go run ./task_support/taskdemo "$example_dir/suggestions"
fi
