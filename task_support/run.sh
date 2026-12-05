#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/keyboard_protocol.c; fi
mkdir -p .task-build
rm -f .task-build/*.o .task-build/libvterm-task.a
for unit in src/*.c; do cc -std=c99 -Iinclude -Isrc -c "$unit" -o ".task-build/$(basename "$unit" .c).o"; done
ar rcs .task-build/libvterm-task.a .task-build/*.o
if [[ $mode == target ]]; then
  rm -f .task-build/target
cc -std=c99 -Iinclude -I. -Itask_support task_support/driver.c tests/keyboard_protocol.c .task-build/libvterm-task.a -o .task-build/target
test -s examples/keyboard_events.c
rm -f .task-build/keyboard-demo
cc -std=c99 -Iinclude examples/keyboard_events.c .task-build/libvterm-task.a -o .task-build/keyboard-demo
.task-build/keyboard-demo > .task-build/demo.log
test -s .task-build/demo.log
cat .task-build/demo.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in negotiation encoding buffers compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -Iinclude task_support/baseline.c .task-build/libvterm-task.a -o .task-build/baseline
if [[ $mode == baseline ]]; then .task-build/baseline --preflight; else .task-build/baseline; fi
