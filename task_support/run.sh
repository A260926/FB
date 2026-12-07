#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/entity_boundary_contract.c; fi
cmake -S . -B .task-build/expat -DEXPAT_BUILD_TOOLS=OFF -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_EXAMPLES=OFF -DEXPAT_BUILD_DOCS=OFF -DEXPAT_SHARED_LIBS=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build .task-build/expat -j 2
cc -std=c99 -Ilib -I.task-build/expat task_support/baseline.c .task-build/expat/libexpat.a -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Ilib -I.task-build/expat task_support/driver.c tests/entity_boundary_contract.c .task-build/expat/libexpat.a -o .task-build/target
cc -std=c99 -Ilib -I.task-build/expat examples/entity_audit.c .task-build/expat/libexpat.a -o .task-build/entity_audit
  output_log=$(mktemp .task-build/output.XXXXXX)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in internal external resume; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
if [[ $mode == target ]]; then
  rm -f .task-build/allowed.out .task-build/blocked.out
  .task-build/entity_audit allow .task-build/allowed.out
  .task-build/entity_audit deny .task-build/blocked.out
  test -s .task-build/allowed.out
  test -s .task-build/blocked.out
  grep -qx 'AUDIT_ALLOWED events=6 private_loads=0' .task-build/allowed.out
  grep -qx 'committed=ASAFEB' .task-build/allowed.out
  grep -qx 'AUDIT_BLOCKED events=2 private_loads=0' .task-build/blocked.out
  ! grep -Eq 'committed=|RESTRICTED' .task-build/blocked.out
  cat .task-build/allowed.out .task-build/blocked.out
fi
