#!/bin/bash
set -euo pipefail
bash task_support/cases.sh target
for file in libHh/CirclePackingMetric.h libHh/CirclePackingMetric.cpp libHh/CirclePackingUv.h libHh/CirclePackingUv.cpp examples/circle_packing.cpp;do test -s "$file";done
compiler=${CXX:-c++}
flags=(-std=c++23 -O1 -g0 -DNDEBUG -I. -ffunction-sections -fdata-sections)
if [[ $(uname -s) == Darwin ]];then linker=(-Wl,-dead_strip);else linker=(-Wl,--gc-sections -pthread);fi
objects=();for source in libHh/*.cpp;do unit=${source##*/};objects+=(".task-build/${unit%.cpp}.o");done
"$compiler" "${flags[@]}" task_support/smoke.cpp "${objects[@]}" "${linker[@]}" -o .task-build/smoke
.task-build/smoke > .task-build/smoke.log 2>&1
cat .task-build/smoke.log
grep -q '^PACKING_FIXED_CONSUMER_OK vertices=7 faces=6$' .task-build/smoke.log
"$compiler" "${flags[@]}" examples/circle_packing.cpp "${objects[@]}" "${linker[@]}" -o .task-build/example
"$compiler" "${flags[@]}" task_support/check_example.cpp "${objects[@]}" "${linker[@]}" -o .task-build/check_example
out=$(mktemp -d);trap 'rm -rf "$out"' EXIT
.task-build/example "$out/chart.m"
test -s "$out/chart.m"
.task-build/check_example "$out/chart.m"
printf 'TARGET_OK\n'
