#!/bin/bash
set -euo pipefail
mkdir -p .task-build
rm -f .task-build/*.o .task-build/libaudit.a
cxx=${CXX:-c++}
"$cxx" -std=c++17 -Wno-c++20-designator -Isrc/asm -c src/asm/meta.cc -o .task-build/meta.o
"$cxx" -std=c++17 -Wno-c++20-designator -Isrc/asm -c src/asm/format.cc -o .task-build/format.o
"$cxx" -std=c++17 -Wno-c++20-designator -Isrc/asm task_support/baseline.cc .task-build/meta.o .task-build/format.o -o .task-build/base
"$cxx" -std=c++17 -Wno-c++20-designator -Isrc/asm src/app/test-endian.cc -o .task-build/endian
case $(uname -s) in
 Darwin) task_gc=-Wl,-dead_strip ;;
 *) task_gc=-Wl,--gc-sections ;;
esac
"$cxx" -std=c++17 -Wno-c++20-designator -ffunction-sections -fdata-sections "$task_gc" -Isrc/asm src/app/test-encoder.cc src/asm/jit.cc .task-build/meta.o .task-build/format.o -o .task-build/encoder
if [[ ${1:-baseline} == target ]]; then
 test -s src/audit/pmp_model.cc
 test -s src/audit/pmp_replay.cc
 for f in src/audit/*.cc; do
  "$cxx" -std=c++17 -Wno-c++20-designator -I. -Isrc/asm -c "$f" -o ".task-build/$(basename "${f%.cc}").o"
 done
 ar rcs .task-build/libaudit.a .task-build/*.o
fi
