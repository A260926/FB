#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
case "${1:-baseline}" in
 baseline)
  go test -v -count=1 -run '^TestSessionBaseline$|^TestRenewToken$|^TestDestroy$' .
  go test -count=1 ./memstore ./mockstore
  ;;
 target)
  test -f scope_test.go
  go test -race -count=1 ./...
  ;;
 *) echo "usage: bash task_support/run.sh baseline|target" >&2; exit 2 ;;
esac
