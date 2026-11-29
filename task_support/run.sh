#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/render_session.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O0 -I. -Ieigenlib task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s wrap/render/render_session.h
test -s wrap/render/render_delta.h
test -s wrap/render/render_delta.cpp
c++ -std=c++17 -O0 -I. -Ieigenlib -include wrap/render/render_session.h -include wrap/render/render_delta.h -c wrap/render/render_delta.cpp -o .task-build/render_delta.o
c++ -std=c++17 -O0 -I. -Ieigenlib -include wrap/render/render_session.h tests/render_session.cpp task_support/driver.c .task-build/render_delta.o -o .task-build/target
c++ -std=c++17 -O0 -I. -Ieigenlib task_support/api_probe.cpp .task-build/render_delta.o -o .task-build/api_probe
.task-build/api_probe
test -s examples/render_session.cpp
c++ -std=c++17 -O0 -I. -Ieigenlib examples/render_session.cpp .task-build/render_delta.o -o .task-build/example
demo_dir=$(mktemp -d .task-build/demo.XXXXXX)
.task-build/example "$demo_dir"
test -s "$demo_dir/before.obj"
test -s "$demo_dir/after.obj"
for artifact in "$demo_dir/before.obj" "$demo_dir/after.obj"; do
  grep -Eq '^v ' "$artifact"
  grep -Eq '^f ' "$artifact"
done
if cmp -s "$demo_dir/before.obj" "$demo_dir/after.obj"; then exit 12; fi
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in fans edits replay; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
