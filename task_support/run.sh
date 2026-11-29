#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/sidedness_cases.c; fi
mkdir -p .task-build
if [[ $mode == target ]]; then
 test -s src/lib/accelerators/normal_cone.h
 test -s src/lib/accelerators/normal_cone.c
 test -s examples/sidedness_preview.c
fi
cmake -S . -B .task-build -DCMAKE_BUILD_TYPE=Debug -DNO_IPO=ON -DTASK_TARGET_MODE="$mode" >.task-build/config.log 2>&1 || { tail -30 .task-build/config.log; exit 1; }
cmake --build .task-build --target task_base task_core --clean-first -j 2 >.task-build/build.log 2>&1 || { tail -30 .task-build/build.log; exit 1; }
if [[ $mode == target ]]; then
  cc -std=c99 -Werror=implicit-function-declaration -D_POSIX_C_SOURCE=200112L -I. -Iinclude -Isrc -Isrc/lib task_support/api_probe.c .task-build/CMakeFiles/lib.dir/src/lib/accelerators/normal_cone.c.o .task-build/libtask_core.a -lpthread -lm -o .task-build/api_probe
.task-build/api_probe
cc -std=c99 -D_POSIX_C_SOURCE=200112L -I. -Iinclude -Isrc -Isrc/lib examples/sidedness_preview.c .task-build/CMakeFiles/lib.dir/src/lib/accelerators/normal_cone.c.o .task-build/libtask_core.a -lpthread -lm -o .task-build/preview
rm -f .task-build/sidedness.ppm
.task-build/preview .task-build/sidedness.ppm
test -s .task-build/sidedness.ppm
cc -std=c99 -D_POSIX_C_SOURCE=200112L -I. -Iinclude -Isrc -Isrc/lib task_support/driver.c task_tests/sidedness_cases.c .task-build/CMakeFiles/lib.dir/src/lib/accelerators/normal_cone.c.o .task-build/libtask_core.a -lpthread -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in cones bindings transport protocol; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/bin/task_base
