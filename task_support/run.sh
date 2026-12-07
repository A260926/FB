#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == baseline ]]; then
 node --experimental-vm-modules task_support/baseline.mjs
elif [[ $mode == target ]]; then
 test -s tests/hot-views.target.mjs
 output_log=$(mktemp)
 trap 'rm -f "$output_log"' EXIT
 set +e
 node --experimental-vm-modules task_support/run-target.mjs >"$output_log" 2>&1
 status=$?
 set -e
 cat "$output_log"
 [[ $status == 0 ]] || exit "$status"
 for group in identity handover recovery; do grep -Eq "^TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"; done
 grep -qx 'TASK_TARGET_DONE' "$output_log"
else exit 2
fi
