#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
# 裸 mktemp 在部分沙箱/新版 macOS 下会解析到不可写的 darwin 用户临时目录，
# 失败时回退到 $TMPDIR 下的显式模板。
log=$(mktemp 2>/dev/null || mktemp "${TMPDIR:-/tmp}/taskcheck.XXXXXX")
trap 'rm -f "$log"' EXIT
# 显式 TAP 报告器：不同 Node 版本对非 TTY 默认报告器不同（Node 26 默认 spec），
# 而下方三个门禁按 TAP 汇总行（# pass / # fail / # skipped）断言。
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
