#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE="${TMPDIR:-/tmp}/workbench-go-cache"
export GOMODCACHE="${TMPDIR:-/tmp}/workbench-module-cache"
go test ./language/... ./gqlerrors/... ./testutil/...
go test . -run 'Test(ThunkResultsProcessedCorrectly|ThunkErrorsAreHandledCorrectly|Query_ErrorPath|MergesParallelFragments)$' -count=1
if [[ $mode == target ]]; then
  test -s batch_resolve_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -race . -run '^TestBatch(Waves|Nulls|Isolation)$' -count=1 -v >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestBatchWaves TestBatchNulls TestBatchIsolation; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
if [[ $mode == baseline ]]; then go run ./cmd/baseline; elif [[ $mode == target ]]; then bash task_support/demo.sh; else exit 2; fi
