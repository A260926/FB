#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
key=$({ find code -type f \( -name '*.cpp' -o -name '*.h' \) -print; printf '%s\n' task_support/build.sh; } | LC_ALL=C sort | xargs shasum -a 256 | shasum -a 256 | cut -d' ' -f1)
libdir=.task-build/objects-$key
if [[ ! -s $libdir/complete ]]; then
 mkdir -p "$libdir"
 for f in code/*.cpp; do
  test -s "$f"
  c++ -std=c++17 -O0 -Icode -I. -c "$f" -o "$libdir/$(basename "$f").o"
 done
 ar rcs "$libdir/libtask.a" "$libdir"/*.o
 printf 'built\n' > "$libdir/complete"
fi
printf '%s\n' "$libdir/libtask.a" > .task-build/library-path
c++ -std=c++17 -O0 -Icode -I. task_support/baseline.cpp task_support/packet_owner.cpp "$libdir/libtask.a" -lpthread -o .task-build/baseline
