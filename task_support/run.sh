#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
case "${1:-baseline}" in
 baseline)
  go test -mod=vendor -v -count=1 -run '^TestExistingAdmission$|^TestWithIncrement$|^TestLimit$|^TestLocalCounter$' .
  ;;
 target)
  test -f concurrency_test.go
  go test -mod=vendor -race -count=1 ./...
  ;;
 *) echo "usage: bash task_support/run.sh baseline|target" >&2; exit 2 ;;
esac
