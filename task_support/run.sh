#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  test -s tests/joint_chroma_cases.cc
  test -s src/xvc_common_lib/joint_chroma.cc
  test -s src/xvc_common_lib/joint_chroma.h
  test -s examples/joint_chroma.cc
fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  c++ -std=c++11 -I . -I src -x c++ task_support/driver.c tests/joint_chroma_cases.cc -x none .task-build/cmake/src/libxvcenc.a .task-build/cmake/src/libxvcdec.a -pthread -o .task-build/target
  ar t .task-build/cmake/src/libxvcenc.a | grep -Fx joint_chroma.cc.o
  c++ -std=c++11 -DTASK_JOINT -I src task_support/smoke.cc .task-build/cmake/src/libxvcenc.a .task-build/cmake/src/libxvcdec.a -pthread -o .task-build/joint_consumer
  c++ -std=c++11 -I src examples/joint_chroma.cc .task-build/cmake/src/libxvcenc.a .task-build/cmake/src/libxvcdec.a -pthread -o .task-build/joint_example
  c++ -std=c++11 -I src task_support/verify_example.cc .task-build/cmake/src/libxvcenc.a .task-build/cmake/src/libxvcdec.a -pthread -o .task-build/verify_example
  rm -f .task-build/new.bin .task-build/new.yuv .task-build/example.bin .task-build/example.yuv
  .task-build/joint_consumer .task-build/new
  .task-build/joint_example .task-build/example.bin .task-build/example.yuv
  .task-build/verify_example .task-build/example.bin .task-build/example.yuv
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in Arithmetic Decision Reference; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/smoke .task-build/baseline
