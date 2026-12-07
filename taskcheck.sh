#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
log="${TMPDIR:-/tmp}/locked-taskcheck.$$.log"
trap 'rm -f "$log"' EXIT
# 固定 TAP 汇总格式（# pass N / # fail 0 / # skipped 0）；
# Node 22 默认即 TAP，Node 26 默认 spec，显式指定以兼容两种运行时。
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
