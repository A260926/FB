#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
# 沙箱环境可能禁止裸 mktemp（macOS Seatplug 限制），改为在 TMPDIR 内取固定前缀日志。
log_dir="${TMPDIR:-/tmp}"
log="$log_dir/taskcheck.$$.log"
trap 'rm -f "$log"' EXIT
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
