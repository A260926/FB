#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s tests/coherence_cases.cpp || { echo "missing/empty tests/coherence_cases.cpp" >&2; exit 10; }
fi
mkdir -p .task-build
cc -std=gnu99 -O1 -g -I. -Isrc checks/baseline.c -o .task-build/baseline
cc -std=gnu99 -O1 -g -Isrc -c src/riscv-disas.c -o .task-build/riscv-disas.o
.task-build/baseline
if [[ $mode == target ]]; then
  bash checks/build-target.sh
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in visibility versions search; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  test -s examples/fence_audit.cpp || { echo "missing/empty examples/fence_audit.cpp" >&2; exit 11; }
  rm -f .task-build/fence-audit .task-build/unsynced.out .task-build/synced.out
  c++ -std=c++17 -O1 -g -I. -Isrc examples/fence_audit.cpp .task-build/librv-audit.a -o .task-build/fence-audit
  .task-build/fence-audit .task-build/unsynced.bin > .task-build/unsynced.out
  .task-build/fence-audit .task-build/synced.bin > .task-build/synced.out
  cat .task-build/unsynced.out .task-build/synced.out
  grep -Fx 'FENCE_AUDIT status=Hazard fetch=24 store=12 byte=24 path=0,4,8,12,16,20,24' .task-build/unsynced.out
  grep -Fx 'FENCE_AUDIT status=Clean' .task-build/synced.out
fi

