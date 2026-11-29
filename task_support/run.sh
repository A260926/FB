#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/bridge_test.c; fi
mkdir -p .task-build
cc -std=c11 -O2 -Wall -Wextra -I. -c adpcm-lib.c -o .task-build/lib.o
cc -std=c11 -O2 -Wall -Wextra -I. -c adpcm-dns.c -o .task-build/dns.o
cc -std=c11 -O2 -I. checks/baseline.c .task-build/lib.o .task-build/dns.o -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c11 -O2 -I. tests/bridge_test.c task_support/driver.c .task-build/lib.o .task-build/dns.o -lm -o .task-build/target
cc -std=c11 -O2 -I. checks/api_consumer.c .task-build/lib.o .task-build/dns.o -lm -o .task-build/consumer
.task-build/consumer
test -s examples/bridge.c
cc -std=c11 -O2 -I. examples/bridge.c .task-build/lib.o .task-build/dns.o -lm -o .task-build/example
rm -f .task-build/example.log
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -qx BRIDGE_EXAMPLE_OK .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in optimal wire failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
