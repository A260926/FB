#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
# 临时日志放在 TMPDIR（沙箱内默认 mktemp 路径可能不可写）；脚本的汇总断言按 TAP 标记编写，
# 因此显式指定 tap reporter（Node 22+ 在非 TTY 下也可能默认 spec，不再输出 '# pass N'）。
log=$(mktemp "${TMPDIR:-/tmp}/taskcheck.XXXXXX")
trap 'rm -f "$log"' EXIT
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
