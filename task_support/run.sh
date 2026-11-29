#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOFLAGS=-mod=vendor
export GOPATH="$PWD/.task-build/gopath" GOCACHE="$PWD/.task-build/gocache"
mode=${1:-baseline}
if [[ $mode == baseline ]]; then
  go build ./internal/... ./pkg/... ./cmd/...
  go run ./task_support/baseline
elif [[ $mode == target ]]; then
  test -s internal/pkg/channelflow/channel_contract_test.go
  test -s examples/channelflow/main.go
  go build ./internal/... ./pkg/... ./cmd/...
  log=.task-build/channel-tests.log
  go test -count=1 -v ./internal/pkg/channelflow -run '^(TestChannelMessages|TestChannelSchedules|TestChannelAnalyzer)$' >"$log" 2>&1
  cat "$log"
  for group in TestChannelMessages TestChannelSchedules TestChannelAnalyzer; do
    grep -Eq "^--- PASS: ${group} " "$log"
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$log"
  done
  ! grep -Eq -- '--- (SKIP|FAIL):' "$log"
  go run ./examples/channelflow .task-build/channel-demo.txt
  diff -u task_support/demo.expected .task-build/channel-demo.txt
  echo CHANNEL_TARGET_COMPLETE
else exit 2; fi
