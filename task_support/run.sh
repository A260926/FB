#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/recover_contract.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=gnu11 -O2 -fwrapv -I. -Itask_support tests/recover_contract.c task_support/driver.c task_support/fixture.c .task-build/libtta.a -o .task-build/target
  cc -std=gnu11 -O2 -fwrapv -I. -Itask_support task_support/api_probe.c task_support/fixture.c .task-build/libtta.a -o .task-build/api_probe
  .task-build/api_probe
  test -s examples/recover.c
  cc -std=gnu11 -O2 -fwrapv -I. -Itask_support examples/recover.c task_support/fixture.c .task-build/libtta.a -o .task-build/demo
  cc -std=c11 -O2 task_support/verify_demo.c -o .task-build/verify_demo
  rm -f .task-build/demo.pcm
  .task-build/demo .task-build/demo.pcm
  test -s .task-build/demo.pcm
  .task-build/verify_demo .task-build/demo.pcm
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in boundaries recovery limits; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
