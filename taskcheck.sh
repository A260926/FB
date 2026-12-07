#!/bin/sh
set -eu
test -s server.mjs
test -s public/index.html
test -s src/core.mjs
test -s test/task.test.mjs
node contract-consumer.mjs
# Use TAP output: the consumer above always checks for "# pass N" style
# summary lines, while newer Node versions default to a different symbol
# prefix.  TAP is stable across versions.
log=$(mktemp "${TMPDIR:-/tmp}/taskcheck.XXXXXX" 2>/dev/null) || log=$(mktemp "./taskcheck.XXXXXX")
trap 'rm -f "$log"' EXIT
node --test-reporter=tap --test test/task.test.mjs > "$log" 2>&1
cat "$log"
grep -Eq '^# pass [1-9][0-9]*$' "$log"
grep -q '^# fail 0$' "$log"
grep -q '^# skipped 0$' "$log"
