#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/partition_cases.c; fi
mkdir -p .task-build
objects=()
for source in src/*.c; do
  object=.task-build/$(basename "${source%.c}").o
  cc -std=c99 -O2 -Isrc -c "$source" -o "$object"
  objects+=("$object")
done
ar rcs .task-build/libh264bsd.a "${objects[@]}"
cc -std=c99 -O2 -Isrc task_support/baseline.c .task-build/libh264bsd.a -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -I. -Isrc task_support/driver.c tests/partition_cases.c .task-build/libh264bsd.a -o .task-build/target
test -s examples/partition_decode.c
cc -std=c99 -O2 -Isrc examples/partition_decode.c .task-build/libh264bsd.a -o .task-build/partition-demo
rm -f .task-build/dp-demo.yuv
.task-build/partition-demo --self-test .task-build/dp-demo.yuv > .task-build/partition-demo.log
cat .task-build/partition-demo.log
grep -Eq '^PARTITION_DEMO_OK pictures=[1-9][0-9]* samples=[1-9][0-9]*$' .task-build/partition-demo.log
test -s .task-build/dp-demo.yuv
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in entropy assembly reference; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
