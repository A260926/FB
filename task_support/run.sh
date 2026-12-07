#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/edit_undo.cxx; fi
mkdir -p .task-build
rm -f .task-build/*.o .task-build/libreplxx.a .task-build/baseline .task-build/target .task-build/pty_baseline
for f in src/*.cpp src/*.cxx; do c++ -std=c++11 -O0 -pthread -DREPLXX_STATIC -Iinclude -Isrc -c "$f" -o ".task-build/$(basename "$f").o"; done
ar rcs .task-build/libreplxx.a .task-build/*.o
if [[ $mode == target ]]; then
  c++ -std=c++11 -O0 -pthread -DREPLXX_STATIC -Iinclude -Isrc -I. -x c++ tests/edit_undo.cxx -x c++ task_support/driver.c -x none .task-build/libreplxx.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in grouping completion_paste history_drafts session; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
c++ -std=c++11 -O0 -pthread -DREPLXX_STATIC -Iinclude -Isrc task_support/baseline.cxx .task-build/libreplxx.a -o .task-build/baseline
.task-build/baseline
case "$(uname -s)" in Darwin) util_link=;; *) util_link=-lutil;; esac
c++ -std=c++11 -O0 -pthread -DREPLXX_STATIC -Iinclude task_support/pty_baseline.cxx .task-build/libreplxx.a $util_link -o .task-build/pty_baseline
.task-build/pty_baseline
