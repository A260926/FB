#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  for required in demo/implicit_skin.h demo/implicit_skin.cpp examples/implicit_bend.cpp; do
    if [[ ! -s "$required" ]]; then
      echo "REQUIRED_PRODUCTION_OR_EXAMPLE_MISSING_OR_EMPTY $required" >&2
      exit 1
    fi
  done
fi
if [[ $mode == target ]]; then test -s tests/implicit_skin.cpp; fi
mkdir -p .task-build
extra_object=""
if [[ -f demo/implicit_skin.cpp ]]; then
 c++ -std=c++17 -O2 -DIQM_HEADLESS -I. -c demo/implicit_skin.cpp -o .task-build/implicit_skin.o
 extra_object=.task-build/implicit_skin.o
fi
c++ -std=c++17 -O2 -DIQM_HEADLESS -I. -c demo/demo.cpp -o .task-build/demo.o
c++ -std=c++17 -O2 -DIQM_HEADLESS -I. task_support/current.cpp .task-build/demo.o $extra_object -o .task-build/current
if [[ $mode == target ]]; then
  c++ -std=c++17 -O2 -DIQM_HEADLESS -I. -x c++ task_support/driver.c tests/implicit_skin.cpp -x none .task-build/demo.o $extra_object -o .task-build/target
  output_log=$(mktemp 2>/dev/null || mktemp .task-build/target-log.XXXXXX)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in field projection response pipeline; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  c++ -std=c++17 -O2 -DIQM_HEADLESS -I. examples/implicit_bend.cpp .task-build/demo.o $extra_object -o .task-build/example
  .task-build/example > .task-build/example.log 2>&1
  cat .task-build/example.log
  grep -Eq "^IMPLICIT_BEND_OK vertices=[1-9][0-9]*$" .task-build/example.log
fi
.task-build/current
