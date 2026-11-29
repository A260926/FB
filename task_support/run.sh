#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || { echo 'unknown mode' >&2; exit 2; }
build=$(mktemp -d "${TMPDIR:-/tmp}/mesh-network-build.XXXXXX")
trap 'rm -rf "$build"' EXIT
flags=(-std=c++17 -O2 -Iinclude -I.)
if [[ $mode == baseline ]]; then
 c++ "${flags[@]}" task_support/baseline.cpp src/*.cpp -o "$build/baseline"
 "$build/baseline"
 exit
fi
for path in src/Mesh2DNetwork.cpp examples/mesh_network.cpp tests/network.cpp; do
 [[ -s $path ]] || { echo "MISSING_REQUIRED $path" >&2; exit 10; }
done
objects=()
for path in src/*.cpp; do
 object="$build/$(basename "${path%.cpp}").o"
 c++ "${flags[@]}" -c "$path" -o "$object"
 objects+=("$object")
done
c++ "${flags[@]}" tests/network.cpp task_support/driver.c "${objects[@]}" -o "$build/regression"
c++ "${flags[@]}" -DTASK_EXAMPLE_LIBRARY -c examples/mesh_network.cpp -o "$build/example.o"
c++ "${flags[@]}" task_support/consumer.cpp "$build/example.o" "${objects[@]}" -o "$build/consumer"
c++ "${flags[@]}" examples/mesh_network.cpp "${objects[@]}" -o "$build/example"
"$build/regression" >"$build/groups.log" 2>&1 || { status=$?; cat "$build/groups.log"; exit "$status"; }
cat "$build/groups.log"
for group in algebra transport energy compat; do
 grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$build/groups.log"
done
grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$build/groups.log"
"$build/example" "$build/example.pcm"
"$build/consumer" "$build/example.pcm" >"$build/consumer.log" 2>&1 || { status=$?; cat "$build/consumer.log"; exit "$status"; }
cat "$build/consumer.log"
grep -Eq '^FIXED_ALGEBRA .* COMPLETE$' "$build/consumer.log"
grep -Eq '^FIXED_MESH .* COMPLETE$' "$build/consumer.log"
echo 'TARGET_BOUND_COMPLETE'
