#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/stitch.c; fi
cmake -S . -B .task-build/cmake -DCMAKE_BUILD_TYPE=Debug
cmake --build .task-build/cmake -j 2
cc -std=c99 -O1 -g -Ivendor/h264bsd/src task_support/decode_flv.c vendor/h264bsd/src/*.c -lm -o .task-build/decode_flv
cc -std=c99 -g -DHAVE_CONFIG_H -I.task-build/cmake -Isrc task_support/baseline.c src/flv.c src/amf.c src/types.c src/info.c src/avc.c src/bitstream.c src/util.c -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c99 -g -I. -Itask_support -Ivendor/h264bsd/src \
    task_support/driver.c task_tests/stitch.c vendor/h264bsd/src/*.c \
    -lm -o .task-build/target
  output_log=.task-build/target-output.log
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in namespace media index; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
ctest --test-dir .task-build/cmake --output-on-failure
.task-build/cmake/src/flvmeta --update task_assets/red.flv .task-build/updated.flv
.task-build/baseline
.task-build/decode_flv task_assets/red.flv 81 90 240
.task-build/decode_flv task_assets/blue.flv 4 41a3ddae89597c83
