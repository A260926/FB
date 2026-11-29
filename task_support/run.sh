#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
rm -rf .task-build
mkdir -p .task-build
if [[ $mode == target ]]; then
  test -s eh_frame.go
  test -s exception_edges.go
  test -s exception_edges_test.go
  test -s examples/exception_edges/example.go
fi
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="$PWD/.task-build/gocache" GOMODCACHE="$PWD/.task-build/gomodcache"
go build ./...
if [[ $mode == target ]]; then
  cp task_support/consumer/main.go.txt .task-build/consumer.go
  go build -a -o .task-build/consumer .task-build/consumer.go
  .task-build/consumer >.task-build/consumer.log 2>&1 || { cat .task-build/consumer.log; exit 7; }
  cat .task-build/consumer.log
  grep -qx 'EXCEPTION_CONSUMER_COMPLETE protected=1010:1020 landing=10a0 return_tail=hit example=1 endian=both' .task-build/consumer.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -count=1 -v -run '^(TestExceptionFrames|TestExceptionActions|TestExceptionQueries)$' . >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestExceptionFrames TestExceptionActions TestExceptionQueries; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -count=1 ./...
go run ./task_support/baseline
go run ./task_support/splitbaseline
