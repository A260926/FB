#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -s editor_target_test.go && -s tests/editor.test.mjs ]]
log=$(mktemp "${TMPDIR:-/tmp}/editor-target.XXXXXX");trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestEditor(Target|RoundTrip|Failure|Integration)$' | tee "$log"
for group in Target RoundTrip Failure Integration;do grep -Eq -- "--- PASS: TestEditor${group} " "$log";! grep -Eq -- "--- SKIP: TestEditor${group} " "$log";done
node --test --test-reporter=tap tests/editor.test.mjs | tee "$log"
grep -Eq '# pass [1-9][0-9]*' "$log"
! grep -Eq '# skipped [1-9][0-9]*' "$log"
node sanity/consumer.mjs
