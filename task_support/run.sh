#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export TEST_SKIP_SENDMAIL=1
export GOCACHE="${TMPDIR:-/tmp}/workbench-workbench-mail-go-cache"
go test -count=1 ./...
if [[ $mode == target ]]; then
  test -s send_context_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -race -count=1 -v -run '^(TestSendContextQueue|TestSendContextPhases|TestSendContextReuse)$' . >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestSendContextQueue TestSendContextPhases TestSendContextReuse; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -count=1 -v -run '^(TestBaseline|TestFinalReplyObservation)$' .
