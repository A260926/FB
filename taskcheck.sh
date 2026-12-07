#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
# 显式指定日志路径：部分受限环境中裸 mktemp 会落到不可写的 Darwin 用户临时目录。
log="${TMPDIR:-/tmp}/taskcheck.$$.log"
: > "$log"
trap 'rm -f "$log"' EXIT
# 显式 TAP 报告：taskcheck 的汇总 grep 依赖 "# pass / # fail / # skipped" 行；
# 新版 Node（24+）在输出重定向时默认 spec 报告，需固定 tap。
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
