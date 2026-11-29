#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s regressions/ck_hp/explore_cases.c; fi
mkdir -p .task-build/ck
(cd .task-build/ck && sh ../../configure --use-cc-builtins > configure.log 2>&1)
cc -std=c99 -O2 -Wall -Wextra -I.task-build/ck/include -Iinclude -I. src/ck_hp.c task_support/baseline.c -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s regressions/ck_hp/explore.h && test -s regressions/ck_hp/explore.c && test -s regressions/ck_hp/client.c && test -s regressions/ck_hp/monitor.c && test -s examples/hp_explore.c && test -s regressions/ck_hp/explore_fuzz.c
cc -std=c99 -O2 -Wall -Wextra -I.task-build/ck/include -Iinclude -I. src/ck_hp.c regressions/ck_hp/explore.c regressions/ck_hp/client.c regressions/ck_hp/monitor.c regressions/ck_hp/explore_fuzz.c task_support/api_probe.c -o .task-build/api_probe
.task-build/api_probe
cc -std=c99 -O2 -Wall -Wextra -I.task-build/ck/include -Iinclude -I. src/ck_hp.c regressions/ck_hp/explore.c regressions/ck_hp/client.c regressions/ck_hp/monitor.c regressions/ck_hp/explore_fuzz.c examples/hp_explore.c -o .task-build/example
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -qx HP_EXPLORE_EXAMPLE_OK .task-build/example.log
cc -std=c99 -O2 -Wall -Wextra -I.task-build/ck/include -Iinclude -I. src/ck_hp.c regressions/ck_hp/explore.c regressions/ck_hp/client.c regressions/ck_hp/monitor.c regressions/ck_hp/explore_fuzz.c task_support/driver.c regressions/ck_hp/explore_cases.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in search lifetime replay; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
