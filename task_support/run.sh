#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/SnapshotTarget.cpp; fi
mkdir -p .task-build
c++ -std=c++14 -O1 -g -pthread -Iinclude task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++14 -O1 -g -pthread -I. -Iinclude -include PolyVox/PagedVolume.h -x c++ task_support/driver.c tests/SnapshotTarget.cpp -o .task-build/target
test -s examples/SnapshotScene.cpp
c++ -std=c++14 -O1 -g -pthread -Iinclude examples/SnapshotScene.cpp -o .task-build/example
rm -f .task-build/snapshot.obj .task-build/current.obj
.task-build/example
test -s .task-build/snapshot.obj
test -s .task-build/current.obj
! cmp -s .task-build/snapshot.obj .task-build/current.obj
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in capture ownership render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
