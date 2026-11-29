#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/baseline.sh
output=$(mktemp)
trap 'rm -f "$output"' EXIT
ruby -Ilib task_support/contract_test.rb | tee "$output"
grep -Fx CONTRACT_OK "$output"
