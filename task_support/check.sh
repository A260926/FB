#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/baseline.sh
output=$(mktemp "${TMPDIR:-/tmp}/cvss-check.XXXXXX")
trap 'rm -f "$output"' EXIT
node --test --test-reporter=tap task_support/contract.test.cjs | tee "$output"
grep -Eq '^# pass [1-9][0-9]*$' "$output"
