#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/baseline.sh
export GOTOOLCHAIN=local GOWORK=off GOPROXY=off GOSUMDB=off GOFLAGS=-mod=vendor
test -f task_support/tlskeylog_test.go || { echo 'missing task_support/tlskeylog_test.go' >&2; exit 1; }
for test_name in TestTLSKeyLogBranchState TestTLSKeyLogClone TestTLSKeyLogLocalCalls TestTLSKeyLogBoundary; do
  if ! go test -list "^$test_name$" ./task_support | grep -Fx "$test_name" >/dev/null; then
    echo "missing $test_name" >&2
    exit 1
  fi
done
exec go test -count=1 ./task_support
