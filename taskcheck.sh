#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
# 显式使用 TAP 报告：不同 Node 版本在非 TTY 下的默认 reporter 不同
# （Node 22 默认 tap，Node 26 默认 spec），本脚本按 TAP 汇总行做断言。
log=$(mktemp 2>/dev/null || echo "./.taskcheck-log.$$")
trap 'rm -f "$log"' EXIT
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
