#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local GOIMAP_TEST_DOVECOT=0
case "${1:-}" in
baseline)
 go run -mod=vendor ./task_support/baseline
 go test -mod=vendor -count=1 ./imapserver ./imapserver/imapmemserver ./internal/...
 ;;
target)
 test -f imapserver/imapmemserver/references_thread_test.go
 log=$(mktemp)
 trap 'rm -f "$log"' EXIT
 go test -mod=vendor -count=1 -timeout 90s -json ./imapserver/imapmemserver -run '^TestReferencesThreadServer$' | tee "$log"
 grep -q 'CHECKS_EXECUTED:' "$log"
 grep -Eq '"Action":"pass","Package":"[^"]+","Test":"TestReferencesThreadServer"' "$log"
 ;;
*) echo 'usage: bash task_support/run.sh baseline|target' >&2; exit 2;;
esac
