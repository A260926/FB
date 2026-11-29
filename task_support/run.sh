#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/stream_contract.c; fi
mkdir -p .task-build
cmake -S . -B .task-build/upstream -DBUILD_SHARED_LIBS=OFF -DPTUNIT=OFF -DPTXED=OFF -DPTTC=OFF -DPTDUMP=OFF -DFEATURE_THREADS=OFF -DDEVBUILD=OFF > .task-build/configure.log
cmake --build .task-build/upstream --target libipt -j2 > .task-build/build.log
cc -std=c11 -O1 -I.task-build/upstream/libipt/include -Ilibipt/include task_support/baseline.c .task-build/upstream/lib/libipt.a -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s libipt/src/pt_stream_decoder.c
cc -std=c11 -O1 -I.task-build/upstream/libipt/include -Ilibipt/include task_support/api_probe.c .task-build/upstream/lib/libipt.a -o .task-build/api_probe
.task-build/api_probe
cc -std=c11 -O1 -I. -I.task-build/upstream/libipt/include -Ilibipt/include task_support/driver.c tests/stream_contract.c .task-build/upstream/lib/libipt.a -o .task-build/target
test -s examples/stream_demo.c
cc -std=c11 -O1 -I.task-build/upstream/libipt/include -Ilibipt/include examples/stream_demo.c .task-build/upstream/lib/libipt.a -o .task-build/demo
.task-build/demo > .task-build/demo.out
grep -qx 'PT_STREAM_DEMO events=1' .task-build/demo.out
cat .task-build/demo.out
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in splits binding backpressure finish; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
