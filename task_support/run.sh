#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
cache_root=$(mktemp -d)
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off CGO_ENABLED=0
export GOCACHE="$cache_root/build" GOMODCACHE="$cache_root/mod"
trap 'rm -rf "$cache_root"' EXIT
mkdir -p .task-build
go build ./pe ./task_support/fixture
if [[ $mode == target ]]; then
  test -s pe/fuzz_layout_contract_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"; rm -rf "$cache_root"' EXIT
  set +e
  bash task_support/test_target.sh >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestLayoutReferences TestLayoutRelocations TestLayoutFailures; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
  grep -Eq '^=== RUN +FuzzLayoutMutation/seed#0$' "$output_log"
  if grep -Eq -- '--- (SKIP|FAIL): FuzzLayoutMutation' "$output_log"; then exit 4; fi
fi
go run ./task_support/baseline
go test ./pe -run '^(TestOpen|TestAddBaseAndSectionRelocations)$' -count=1
