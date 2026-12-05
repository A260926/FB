#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOWORK=off GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="${TMPDIR:-/tmp}/runtime-case_feaf933a-go-build"
test -s tests/informational_test.go
grep -Eq '\.(Fatal|Fatalf|Error|Errorf)\(' tests/informational_test.go
listed="$(go test -mod=vendor ./tests -list '^TestInformational')"
grep -q '^TestInformational' <<< "$listed"
logfile="$(mktemp)"
trap 'rm -f "$logfile"' EXIT
go test -mod=vendor -count=1 -race -v ./tests -run '^TestInformational' | tee "$logfile"
grep -q '^--- PASS: TestInformational' "$logfile"
if grep -q -- '--- SKIP:' "$logfile"; then exit 1; fi
