#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOWORK=off GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
export GOCACHE="${TMPDIR:-/tmp}/runtime-case_c6625379-go-build"
test -s tests/migration_test.go
grep -Eq '\.(Fatal|Fatalf|Error|Errorf)\(' tests/migration_test.go
listed="$(go test ./tests -list '^TestMigration')"
grep -q '^TestMigration' <<< "$listed"
logfile="$(mktemp)"
trap 'rm -f "$logfile"' EXIT
go test -count=1 -v ./tests -run '^TestMigration' | tee "$logfile"
grep -q '^--- PASS: TestMigration' "$logfile"
if grep -q -- '--- SKIP:' "$logfile"; then exit 1; fi
exec go test -count=1 .
