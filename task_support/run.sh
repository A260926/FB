#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/pmp_cases.cc; fi
bash task_support/build.sh "$mode"
if [[ $mode == target ]]; then
  test -s examples/pmp_audit.cc
${CXX:-c++} -std=c++17 -I. -Isrc/asm -x c++ task_support/driver.c tests/pmp_cases.cc -x none .task-build/libaudit.a -o .task-build/target
${CXX:-c++} -std=c++17 -I. -Isrc/asm task_support/api_consumer.cc .task-build/libaudit.a -o .task-build/api-consumer
.task-build/api-consumer
${CXX:-c++} -std=c++17 -I. -Isrc/asm examples/pmp_audit.cc .task-build/libaudit.a -o .task-build/example
rm -f .task-build/demo.txt
.task-build/example task_support/demo.bin .task-build/demo.txt
cmp task_support/demo.expected .task-build/demo.txt
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in csr locks priority timeline errors; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/base
.task-build/endian
.task-build/encoder
echo ORIGINAL_ENCODER_ENDIAN_COMPLETE
