#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/associated-text.c; fi
bash checks/build.sh
mkdir -p .task-build
if [[ $mode == target ]]; then
  test -s examples/associated-text-demo.c
bash checks/link.sh .task-build/associated-demo examples/associated-text-demo.c
.task-build/associated-demo
bash checks/link.sh .task-build/target task_support/driver.c checks/associated-text.c
  output_log=$(mktemp "${TMPDIR:-/tmp}/dte-target-XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in text_delivery command_routing history_macro; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
./build/test/test -C
bash checks/link.sh .task-build/packet-baseline checks/packet-baseline.c
.task-build/packet-baseline
