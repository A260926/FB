#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
if [[ "$mode" == target ]]; then
  test -s re2/testing/compile_work_contract.cc
  test -s examples/compile_work.cc
fi
mkdir -p .task-build
make -j2 CXXFLAGS='-O2 -g -std=c++11' obj/libre2.a obj/test/re2_test obj/test/simplify_test >.task-build/build.log 2>&1
c++ -std=c++11 -pthread -I. task_support/baseline.cc obj/libre2.a -o .task-build/baseline
.task-build/baseline
obj/test/re2_test >.task-build/re2-test.log 2>&1
obj/test/simplify_test >.task-build/simplify-test.log 2>&1
printf 'RE2_UPSTREAM_TESTS_OK re2_test simplify_test\n'
if [[ "$mode" == target ]]; then
  c++ -std=c++11 -pthread -I. re2/testing/compile_work_contract.cc obj/libre2.a -o .task-build/compile-work-test
  .task-build/compile-work-test
  c++ -std=c++11 -pthread -I. examples/compile_work.cc obj/libre2.a -o .task-build/compile-work-demo
  .task-build/compile-work-demo | tee .task-build/demo.log
  grep -q 'COMPILE_WORK_DEMO_OK' .task-build/demo.log
fi
