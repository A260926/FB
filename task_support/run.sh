#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOENV=off GOFLAGS=-mod=vendor GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off; export GOCACHE="${GOCACHE:-${TMPDIR:-/tmp}/workbench-go-cache}"; sh scripts/build.sh
if [[ $mode == target ]]; then
  test -s internal/session/jobcontrol_target_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  { go test -race -count=1 -v ./internal/session -run '^(TestJobTerminalOwnership|TestJobKernelStates|TestJobLifecycle)$' && go run ./task_support/consumer && test -s examples/jobcontrol/main.go && mkdir -p out && rm -f out/jobcontrol.json && go run ./examples/jobcontrol -out out/jobcontrol.json && go run ./task_support/examplecheck out/jobcontrol.json; } >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestJobTerminalOwnership TestJobKernelStates TestJobLifecycle; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -race -count=1 -v ./internal/session ./internal/web -run '^TestBaseline'
