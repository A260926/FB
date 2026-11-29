#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/flood_guard.c; fi
mkdir -p .task-build
cc -std=c99 -O2 -Wall -Wextra -I. -c hashmap.c -o .task-build/hashmap.o
production_objects=(.task-build/hashmap.o)
if [[ -f hashmap_flood.c ]]; then
  cc -std=c99 -O2 -Wall -Wextra -I. -c hashmap_flood.c -o .task-build/hashmap_flood.o
  production_objects+=(.task-build/hashmap_flood.o)
fi
cc -std=c99 -O2 -I. task_support/baseline.c "${production_objects[@]}" -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -Wall -Wextra -Werror=implicit-function-declaration -I. task_support/driver.c tests/flood_guard.c "${production_objects[@]}" -o .task-build/target
cc -std=c99 -O2 -Wall -Wextra -Werror=implicit-function-declaration -I. task_support/contract_probe.c "${production_objects[@]}" -o .task-build/contract-probe
.task-build/contract-probe
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in collisions transition ownership; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  test -s examples/flood_demo.c
  rm -f .task-build/flood-demo.txt .task-build/flood-demo
  cc -std=c99 -O2 -Werror=implicit-function-declaration -I. examples/flood_demo.c "${production_objects[@]}" -o .task-build/flood-demo
  .task-build/flood-demo > .task-build/flood-demo.txt
  cat .task-build/flood-demo.txt
  grep -qx 'protected=1 count=40' .task-build/flood-demo.txt
fi
.task-build/baseline
