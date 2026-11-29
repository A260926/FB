#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build
includes=(-IliveMedia/include -Igroupsock/include -IUsageEnvironment/include -IBasicUsageEnvironment/include -I.)
flags=(-std=c++17 -DNO_OPENSSL=1 -DSOCKLEN_T=socklen_t -O0)
if [[ $(uname) == Darwin ]]; then flags+=(-DBSD=1 -DHAVE_SOCKADDR_LEN=1); fi
# Cache key covers every input byte. New or same-second replaced sources select a new object directory.
key=$(find liveMedia groupsock UsageEnvironment BasicUsageEnvironment -type f \( -name '*.cpp' -o -name '*.c' -o -name '*.hh' -o -name '*.h' \) -print | LC_ALL=C sort | xargs shasum -a 256 | shasum -a 256 | cut -d' ' -f1)
libdir=.task-build/objects-$key
if [[ ! -s $libdir/complete ]]; then
 mkdir -p "$libdir"
 export TASK_LIBDIR="$PWD/$libdir"
 find liveMedia groupsock UsageEnvironment BasicUsageEnvironment -maxdepth 1 -name '*.cpp' -print | LC_ALL=C sort > .task-build/sources.txt
 cat .task-build/sources.txt | xargs -P 4 -I '{}' bash -c '
  set -e
  opts=(-std=c++17 -DNO_OPENSSL=1 -DSOCKLEN_T=socklen_t -O0)
  if [[ $(uname) == Darwin ]]; then opts+=(-DBSD=1 -DHAVE_SOCKADDR_LEN=1); fi
  obj=${1//\//_}.o
  c++ "${opts[@]}" -IliveMedia/include -Igroupsock/include -IUsageEnvironment/include -IBasicUsageEnvironment/include -I. -c "$1" -o "$TASK_LIBDIR/$obj"
 ' _ '{}'
 for f in liveMedia/*.c groupsock/*.c UsageEnvironment/*.c BasicUsageEnvironment/*.c; do
  if [[ -f $f ]]; then cc -DNO_OPENSSL=1 -DSOCKLEN_T=socklen_t "${includes[@]}" -c "$f" -o "$libdir/${f//\//_}.o"; fi
 done
 ar rcs "$libdir/libtask.a" "$libdir"/*.o
 printf 'built\n' > "$libdir/complete"
fi
printf '%s\n' "$libdir/libtask.a" > .task-build/library-path
c++ "${flags[@]}" "${includes[@]}" task_support/baseline.cpp "$libdir/libtask.a" -lpthread -o .task-build/baseline
