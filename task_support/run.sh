#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/secret_flow_cases.c; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  cc -std=c99 -UNDEBUG -DZYDIS_STATIC_BUILD -DZYCORE_STATIC_BUILD -I. -Iinclude -Idependencies/zycore/include -I.task-build/zydis task_support/driver.c tests/secret_flow_cases.c .task-build/zydis/libZydis.a .task-build/zydis/zycore/libZycore.a -lpthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in control lanes sinks; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  cc -std=c99 -UNDEBUG -DZYDIS_STATIC_BUILD -DZYCORE_STATIC_BUILD -Iinclude -Idependencies/zycore/include -I.task-build/zydis task_support/api_smoke.c .task-build/zydis/libZydis.a .task-build/zydis/zycore/libZycore.a -lpthread -o .task-build/api-smoke
  .task-build/api-smoke
  test -s examples/secret_flow.c
  rm -f .task-build/secret-flow-demo .task-build/secret-flow-demo.stdout
  cc -std=c99 -UNDEBUG -DZYDIS_STATIC_BUILD -DZYCORE_STATIC_BUILD -Iinclude -Idependencies/zycore/include -I.task-build/zydis examples/secret_flow.c .task-build/zydis/libZydis.a .task-build/zydis/zycore/libZycore.a -lpthread -o .task-build/secret-flow-demo
  .task-build/secret-flow-demo > .task-build/secret-flow-demo.stdout
  cat .task-build/secret-flow-demo.stdout
  grep -qx SECRET_FLOW_DEMO_OK .task-build/secret-flow-demo.stdout
fi
.task-build/baseline
