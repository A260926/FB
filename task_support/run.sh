#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 2
if [[ $mode == baseline ]]; then
  test -x .task-build/build/pbrt
  test -x .task-build/build/task_pfm
  bash repro/baseline.sh
  exit 0
fi
for path in src/integrators/replica_exchange.cpp examples/replica_exchange.cpp tests/replica_exchange_cases.cpp scenes/replica-room.pbrt; do
  if [[ ! -s $path ]]; then echo "MISSING_TARGET_INPUT $path" >&2; exit 3; fi
done
cmake -S . -B .task-build/build -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release
# Compile current production and consumers, even if timestamps were preserved.
# Dependencies built by install may be reused. Production objects and libraries are rebuilt.
find .task-build/build/CMakeFiles/pbrt.dir -name '*.o' -delete
for name in task_cases task_replica; do
  if [[ -d .task-build/build/CMakeFiles/$name.dir ]]; then
    find ".task-build/build/CMakeFiles/$name.dir" -name '*.o' -delete
  fi
done
rm -f .task-build/build/libpbrt.a .task-build/build/task_cases .task-build/build/task_replica
cmake --build .task-build/build --target task_cases task_replica pbrt_exe task_pfm -j "${TASK_JOBS:-4}"
output_log=$(mktemp)
trap 'rm -f "$output_log"' EXIT
capture() {
  local status=0
  "$@" >"$output_log" 2>&1 || status=$?
  cat "$output_log"
  [[ $status == 0 ]] || return "$status"
}
capture .task-build/build/task_cases
for group in transitions lazy_state transport; do
  grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
done
grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
# First call must use the requested example; the other two call pbrt directly.
capture .task-build/build/task_replica example scenes/replica-room.pbrt .task-build/replica-room.pfm 8
grep -qx 'REPLICA_CONSUMER_COMPLETE mode=example interval=8' "$output_log"
.task-build/build/task_pfm .task-build/replica-room.pfm
capture .task-build/build/task_replica direct task_support/fixtures/interval-7.pbrt .task-build/interval-7.pfm 7
grep -qx 'REPLICA_CONSUMER_COMPLETE mode=direct interval=7' "$output_log"
.task-build/build/task_pfm .task-build/interval-7.pfm
capture .task-build/build/task_replica direct repro/mlt.pbrt .task-build/disabled.pfm 0
grep -qx 'REPLICA_CONSUMER_COMPLETE mode=direct interval=0' "$output_log"
.task-build/build/task_pfm .task-build/disabled.pfm
bash repro/baseline.sh
echo REPLICA_TARGET_COMPLETE
