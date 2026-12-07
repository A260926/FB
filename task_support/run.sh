#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOCACHE="${TMPDIR:-/tmp}/workbench-CHECK-go-cache" GOMODCACHE="${TMPDIR:-/tmp}/workbench-CHECK-go-mod" GOPROXY=off GOTOOLCHAIN=local
go build ./portal ./cmd/baseline
if [[ $mode == target ]]; then
  test -s mount_redirect_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -race . -run '^(TestMountLocation|TestMountCommit|TestMountIsolation)$' -count=1 -v -timeout=20s >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestMountLocation TestMountCommit TestMountIsolation; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
if [[ $mode == target ]]; then bash task_support/demo.sh; fi
go test . -count=1 -timeout=30s
go run ./cmd/baseline
