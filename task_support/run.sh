#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE="${GOCACHE:-${TMPDIR:-/tmp}/workbench-workbench-go-cache}"
go build . ./lzma ./xio ./devcheck/fixture
if [[ $mode != baseline && $mode != target ]]; then exit 2; fi
if [[ $mode == target ]]; then
  rm -rf task_support/output
  mkdir -p task_support/output
  test -s budget_contract_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -count=1 -timeout=60s -v -run "^Test(AdmissionRaw|AdmissionContainers|AdmissionFailures)$" . >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestAdmissionRaw TestAdmissionContainers TestAdmissionFailures; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
  test -s examples/budget/main.go
  cp task_support/consumer.go.in task_support/output/consumer.go
  go run task_support/output/consumer.go
  go run ./examples/budget task_support/output/example.json
  test -s task_support/output/example.json
  go run ./task_support/checkexample task_support/output/example.json
fi
go test -count=1 -timeout=60s -run "^(TestReaderConfigVerifyDoesNotChangeConfig|TestReaderDictionaryLimitMultipleStreams|TestReaderDictionaryLimitMultipleBlocks|TestReaderRejectsOversizedDictionaryBeforePayload|TestReaderSimple|TestReader2BadLcLpFile)$" . ./lzma
go run ./devcheck/baseline
