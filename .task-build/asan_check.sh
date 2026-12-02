#!/bin/bash
# Sanitizer verification for the temporal path: builds the same source set as
# task_support/build.sh plus the task driver and test with AddressSanitizer and
# UndefinedBehaviorSanitizer, then runs the full task suite.
set -euo pipefail
cd "$(dirname "$0")/.."

SRCS=$(find src/zimg graphengine/graphengine -name '*.cpp' -type f | LC_ALL=C sort | awk '$0 !~ /\/(x86|arm)\//')

# shellcheck disable=SC2086
c++ -std=c++17 -O1 -g -pthread \
  -Isrc -Isrc/zimg -Isrc/zimg/api -Igraphengine/include -I. \
  -DGRAPHENGINE_IMPL_NAMESPACE=zimg -DZIMG_GRAPHENGINE_API \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  task_support/driver.c test/temporal_task.cpp $SRCS \
  -o .task-build/target_asan

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1:print_stats=0}" \
  UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1}" \
  .task-build/target_asan
