#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
go build .
if [[ $mode == target ]]; then
  test -s task_cases_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  cp task_support/public_contract_test.go.txt zz_task_public_contract_test.go && go test -v . -run '^(TestPublicContract|TestTaskNormal|TestTaskInteraction|TestTaskFailure)$' -count=1 >"$output_log" 2>&1 && test -s examples/fec/main.go && go run ./examples/fec > .task-build-example.log && cat .task-build-example.log && grep -q "FEC_REPLAY_OK" .task-build-example.log
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestTaskNormal TestTaskInteraction TestTaskFailure; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go run ./task_support/baseline
