#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/learning_contract.c; fi
bash scripts/build.sh
if [[ $mode == target ]]; then
  bash task_support/link.sh tests/learning_contract.c task_support/driver.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in composition receipts storage; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
 .task-build/build/baseline
if [[ $mode == target ]]; then
  test -s examples/confirmed_learning.c
  rm -rf reports
  mkdir reports
  bash task_support/link.sh task_support/consumer.c -o .task-build/consumer
  .task-build/consumer > reports/consumer.log 2>&1
  cat reports/consumer.log
  test -s reports/consumer.json
  grep -Fq 'CONFIRMED_LEARNING_CONSUMER shared=latest prefix=isolated atomic-retry=2' reports/consumer.log
  bash task_support/link.sh -include task_support/example_probe.h examples/confirmed_learning.c -o .task-build/example
  .task-build/example > reports/example.log 2>&1
  cat reports/example.log
  test -s reports/example.log
  grep -Fq 'accepted=測試' reports/example.log
  grep -Fq 'rejected-learning=0' reports/example.log
  grep -Fxq 'EXAMPLE_DECISIONS_COMPLETE' reports/example.log
fi
