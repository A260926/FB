#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="${TMPDIR:-/tmp}/workbench-ergo-go-cache"
export TASK_ERGO_BINARY=$(mktemp "${TMPDIR:-/tmp}/workbench-ergo.XXXXXX")
trap 'rm -f "$TASK_ERGO_BINARY"' EXIT
go build -mod=vendor -tags sqlite -o "$TASK_ERGO_BINARY" .
if [[ $mode == target ]]; then
  test -s irc/message_edit_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log" "$TASK_ERGO_BINARY"' EXIT
  set +e
  go test -mod=vendor -tags sqlite -race -count=1 -v -timeout=90s -run '^(TestEditLive|TestEditHistory|TestEditConflict)$' ./irc >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestEditLive TestEditHistory TestEditConflict; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -mod=vendor -tags sqlite -race -count=1 -v -timeout=90s -run '^TestChatHistory$' ./irc
