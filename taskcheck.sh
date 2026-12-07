#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
log=$(mktemp "${TMPDIR:-/tmp}/fare-taskcheck.XXXXXX")
trap 'rm -f "$log"' EXIT
node --test --test-reporter=tap test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
