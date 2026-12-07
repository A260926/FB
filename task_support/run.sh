#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOENV=off GOFLAGS=-mod=vendor GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="${TMPDIR:-/tmp}/workbench-go-build" GOMODCACHE="${TMPDIR:-/tmp}/workbench-go-unused"
if [[ $mode == target ]]; then
  test -s imapserver/imapmemserver/multiappend_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -count=1 -timeout=45s -v ./imapserver/imapmemserver -run "^TestMultiAppend(Wire|Atomic|Recovery)$" >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestMultiAppendWire TestMultiAppendAtomic TestMultiAppendRecovery; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
bash task_support/verify.sh "$mode"
