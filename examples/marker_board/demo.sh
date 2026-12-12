#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repository=$(CDPATH= cd -- "$here/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cmake -S "$repository" -B "$work/build" -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLE=OFF >"$work/build.log" 2>&1 ||
    { cat "$work/build.log"; exit 1; }
cmake --build "$work/build" --parallel 2 >>"$work/build.log" 2>&1 ||
    { cat "$work/build.log"; exit 1; }
"${CXX:-c++}" -std=c++11 -O2 -I"$repository/include" -I"$work/build/include" \
    "$here/probe.cpp" "$work/build/libezc3d.a" -o "$work/observe"
python3 -B "$here/recording.py" "$work/observe" "$work"
