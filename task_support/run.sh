#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOCACHE="$PWD/.task-build/go-cache"
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
mode=${1:-baseline}
case "$mode" in
  baseline) go test -count=1 -v -run '^(TestCSIParse|TestSTRParse|TestParseColor|TestPlainChars|TestNewline)$' ./... ;;
  target)
    test -s scrollback_target_test.go || { echo "missing scrollback_target_test.go" >&2; exit 2; }
    go test -list '^TestScrollbackContract$' . | grep -Fx TestScrollbackContract >/dev/null
    go test -count=1 -v ./...
    ;;
  *) echo "usage: bash task_support/run.sh baseline|target" >&2; exit 2 ;;
esac
