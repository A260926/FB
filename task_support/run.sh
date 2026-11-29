#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s tests/audit_contract.c || { echo "missing/empty tests/audit_contract.c" >&2; exit 10; }
fi
mkdir -p .task-build
cc -std=c99 -O1 -g -I. checks/baseline.c -o .task-build/baseline
cc -std=c99 -O1 -g -I. -c checks/production.c -o .task-build/production.o
if [[ $mode == target ]]; then
  cc -std=c99 -O1 -g -I. task_support/driver.c tests/audit_contract.c .task-build/production.o -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in layout tree publication; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  c++ -std=c++11 -O1 -g -I. checks/api_consumer.cpp .task-build/production.o -o .task-build/api-consumer
  .task-build/api-consumer
  test -s examples/audit_image.c || { echo "missing/empty examples/audit_image.c" >&2; exit 11; }
  rm -f .task-build/audit-image .task-build/example.out
  cc -std=c99 -O1 -g -I. examples/audit_image.c .task-build/production.o -o .task-build/audit-image
  .task-build/audit-image > .task-build/example.out
  cat .task-build/example.out
  grep -Fx 'AUDIT_IMAGE_OK allocated=192 free=768' .task-build/example.out
fi
.task-build/baseline
