#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -s editor_target_test.go && -s tests/editor.test.mjs ]]
# 优先系统临时目录；在受限沙盒里其不可写时回退到仓库内可写目录。
log=$(mktemp 2>/dev/null || mktemp ./editor-sanity.XXXXXX)
trap 'rm -f "$log"' EXIT
go test -count=1 -v . -run '^TestEditor(Target|RoundTrip|Failure|Integration)$' | tee "$log"
for group in Target RoundTrip Failure Integration;do grep -Eq -- "--- PASS: TestEditor${group} " "$log";! grep -Eq -- "--- SKIP: TestEditor${group} " "$log";done
node --test tests/editor.test.mjs | tee "$log"
grep -Eq '# pass [1-9][0-9]*' "$log"
! grep -Eq '# skipped [1-9][0-9]*' "$log"
node sanity/consumer.mjs
