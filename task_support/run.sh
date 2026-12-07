#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) echo 'mode must be baseline or target' >&2; exit 2;; esac
export GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off
work_dir=$(mktemp -d)
trap 'rm -rf "$work_dir"' EXIT
export GOCACHE="$work_dir/cache"
if [[ "$mode" == target ]]; then
  rm -f reports/recovery.json reports/probe.json
  test -s examples/recovery/main.go || { echo "missing or empty examples/recovery/main.go" >&2; exit 3; }
fi
bash task_support/checks.sh "$mode"
if [[ "$mode" == target ]]; then
  go test -race -count=1 -timeout=90s ./internal/outbox
  go build -o "$work_dir/maild" ./cmd/maild
  go run ./task_support/probe -maild "$work_dir/maild"
  go run ./examples/recovery
  go run ./task_support/probe -check-example
  test -s reports/probe.json
fi
