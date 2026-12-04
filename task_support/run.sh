#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/bounded_recursion.cpp; fi
cmake -S task_support -B .task-build -DCMAKE_BUILD_TYPE=Debug > .task-build-config.log 2>&1
cmake --build .task-build -j2 > .task-build-compile.log 2>&1
if [[ $mode == target ]]; then
 test -s hlslang/GLSLCodeGen/boundedRecursion.cpp
 test -s hlslang/GLSLCodeGen/boundedRecursion.h
fi
if [[ $mode == target ]]; then
  ${CXX:-c++} -std=c++11 -Iinclude task_support/probe.cpp .task-build/libhlsl2glsl.a -pthread -o .task-build/probe
.task-build/probe
${CXX:-c++} -std=c++11 -I. -Iinclude -x c++ task_support/driver.c tests/bounded_recursion.cpp -x none .task-build/libhlsl2glsl.a -pthread -o .task-build/target
  output_log=$(mktemp 2>/dev/null || mktemp .task-build/target-log.XXXXXX)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in lowering continuations limits compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
 test -s examples/bounded_material.cpp
 ${CXX:-c++} -std=c++11 -Iinclude examples/bounded_material.cpp .task-build/libhlsl2glsl.a -pthread -o .task-build/example
 rm -f .task-build/bounded-material.glsl
 .task-build/example .task-build/bounded-material.glsl
 test -s .task-build/bounded-material.glsl
 grep -q gl_FragData .task-build/bounded-material.glsl
fi
.task-build/baseline
bash task_support/execute_baseline.sh
