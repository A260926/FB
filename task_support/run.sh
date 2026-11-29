#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/visibility_cases.c; fi
mkdir -p .task-build
bash task_support/extract.sh
cc=${CC:-cc}
flags="-std=c99 -O1 -I. -Isrc -Itask_support/headless -Ideps/noise -Ideps/tinycthread"
production="src/map.c src/item.c src/cube.c src/matrix.c src/sign.c src/world.c deps/noise/noise.c task_support/headless.c"
if [[ $mode == baseline ]]; then
  if [[ -e src/visibility.h || -e src/visibility.c ]]; then
    test -s src/visibility.h
    test -s src/visibility.c
    flags="$flags -DTASK_WITH_VISIBILITY -include src/visibility.h"
    production="$production src/visibility.c"
  fi
  $cc $flags $production task_support/baseline.c -lm -o .task-build/baseline
elif [[ $mode != target ]]; then
  exit 2
fi
if [[ $mode == target ]]; then
  test -s src/visibility.h
test -s src/visibility.c
test -s examples/visibility_demo.c
$cc $flags -DTASK_TARGET -include src/visibility.h $production src/visibility.c task_support/api_probe.c -lm -o .task-build/api_probe
.task-build/api_probe
$cc $flags -DTASK_TARGET -include src/visibility.h $production src/visibility.c examples/visibility_demo.c -lm -o .task-build/visibility_demo
rm -f .task-build/visibility.txt
.task-build/visibility_demo
test -s .task-build/visibility.txt
$cc $flags -DTASK_TARGET -include src/visibility.h $production src/visibility.c task_support/driver.c tests/visibility_cases.c -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in topology lifecycle render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == baseline ]]; then .task-build/baseline; fi
