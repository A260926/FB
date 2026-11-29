#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/run.sh target
c++ -std=c++17 -Isrc/lib/libdwarf -Isrc/layout -Itask_support task_support/consumer.cc ./*.o .task-build/cmake/src/lib/libdwarf/libdwarf.a -o .task-build/consumer
.task-build/consumer
test -s examples/layout_compare.cc
c++ -std=c++17 -Isrc/lib/libdwarf -Isrc/layout -Itask_support examples/layout_compare.cc ./*.o .task-build/cmake/src/lib/libdwarf/libdwarf.a -o .task-build/layout_compare
example_log=$(mktemp)
trap 'rm -f "$example_log"' EXIT
.task-build/layout_compare .task-build/base.elf 20 .task-build/base.elf 20 >"$example_log"
grep -qx compatible "$example_log"
.task-build/layout_compare .task-build/base.elf 12 .task-build/base.elf 51 >"$example_log"
grep -qx incompatible "$example_log"
printf 'LAYOUT_EXAMPLE_OK\n'
