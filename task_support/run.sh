#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOPROXY=off GOSUMDB=off GOCACHE="${TMPDIR:-/tmp}/workbench-go-build"; go build -mod=vendor ./...
if [[ $mode == target ]]; then
  test -s server/notify_target_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -mod=vendor -race ./server -run '^(TestNotifyPreferences|TestNotifyProjection|TestNotifyMutations)$' -count=1 -timeout=60s -v >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestNotifyPreferences TestNotifyProjection TestNotifyMutations; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -mod=vendor ./server -run '^TestNotifyBaseline$' -count=1 -timeout=30s -v && go test -mod=vendor ./...
