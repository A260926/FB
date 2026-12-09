#!/bin/sh
# Build cbordump, then report heap traffic of `cbordump -j` on a few hostile inputs.
# usage: tools/allocwatch/run.sh [build-dir]
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
build=${1:-$root/build}
cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >/dev/null
cmake --build "$build" --target cbordump -j4 >/dev/null
cc -O2 -dynamiclib -o "$build/allocwatch.dylib" "$root/tools/allocwatch/allocwatch.c"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
printf '%-20s %9s %9s %9s %12s %12s  %s\n' sample in_bytes out_bytes exit alloc_calls peak_heap stderr
for name in $(python3 "$root/tools/allocwatch/samples.py" "$work"); do
    rc=0
    ALLOCWATCH_OUT="$work/stat" DYLD_INSERT_LIBRARIES="$build/allocwatch.dylib" \
        "$build/tools/cbordump/cbordump" -j "$work/$name" >"$work/out" 2>"$work/err" || rc=$?
    calls=$(awk '$1=="calls"{print $2}' "$work/stat")
    peak=$(awk '$1=="peak"{print $2}' "$work/stat")
    printf '%-20s %9d %9d %9d %12d %12d  %s\n' "$name" "$(wc -c <"$work/$name")" "$(wc -c <"$work/out")" \
        "$rc" "$calls" "$peak" "$(sed 's/.*: //' "$work/err" | head -n1)"
done
