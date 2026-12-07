#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
log=$(mktemp 2>/dev/null || echo ".taskcheck-test.log.$$")
trap 'rm -f "$log"' EXIT
# 显式 TAP：不同 Node 版本（22 默认 TAP、26 默认 spec）的摘要行格式不同，
# 下面三条 grep 针对 TAP 摘要（# pass / # fail / # skipped）。
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
