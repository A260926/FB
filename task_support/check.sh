#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/baseline.sh
output=$(mktemp "${TMPDIR:-/tmp}/gofuzz-check.XXXXXX")
trap 'rm -f "$output"' EXIT
env GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off go test -count=1 -v ./tests | tee "$output"
grep -Eq '^--- PASS: Test' "$output"
