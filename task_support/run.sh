#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || { echo 'unknown mode' >&2; exit 2; }
build=$(mktemp -d "${TMPDIR:-/tmp}/curve-crunch-build.XXXXXX")
trap 'rm -rf "$build"' EXIT
flags=(-std=c++17 -O2 -Iinclude -Ivendor -I.)
if [[ $mode == baseline ]]; then
 c++ "${flags[@]}" task_support/baseline.cpp -o "$build/baseline"
 "$build/baseline"
 exit
fi
for path in src/curve-crunch.cpp examples/curve_crunch.cpp tests/curve_crunch.cpp; do
 [[ -s $path ]] || { echo "MISSING_REQUIRED $path" >&2; exit 10; }
done
c++ "${flags[@]}" -c src/curve-crunch.cpp -o "$build/production.o"
c++ "${flags[@]}" tests/curve_crunch.cpp task_support/driver.c "$build/production.o" -o "$build/regression"
c++ "${flags[@]}" -DTASK_EXAMPLE_LIBRARY -c examples/curve_crunch.cpp -o "$build/example.o"
c++ "${flags[@]}" task_support/consumer.cpp "$build/example.o" "$build/production.o" -o "$build/consumer"
c++ "${flags[@]}" examples/curve_crunch.cpp "$build/production.o" -o "$build/example"
"$build/regression" >"$build/groups.log" 2>&1 || { status=$?; cat "$build/groups.log"; exit "$status"; }
cat "$build/groups.log"
for group in adaa curves streaming legacy; do
 grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$build/groups.log"
done
grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$build/groups.log"
"$build/example" "$build/example.pcm"
"$build/consumer" "$build/example.pcm" >"$build/consumer.log" 2>&1 || { status=$?; cat "$build/consumer.log"; exit "$status"; }
cat "$build/consumer.log"
grep -Eq '^FIXED_KERNEL .* COMPLETE$' "$build/consumer.log"
grep -Eq '^FIXED_CRUNCH .* COMPLETE$' "$build/consumer.log"
echo 'TARGET_BOUND_COMPLETE'
