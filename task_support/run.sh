#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/test_uv_unwrap.cpp; fi
mkdir -p .task-build
build_dir=$(mktemp -d .task-build/build.XXXXXX)
flags=(-std=c++17 -O0 -DNDEBUG -DPOLYMESH_ENABLE_ASSERTIONS -I. -Isrc -Itask_support/vendor)
if [[ $mode == target ]]; then
  test -s src/polymesh/algorithms/uv_unwrap.hh
  test -s src/polymesh/algorithms/uv_unwrap.cc
  grep -Fxq src/polymesh/algorithms/uv_unwrap.cc task_support/core-sources.txt
  flags+=(-include polymesh/algorithms/uv_unwrap.hh)
fi
core_objects=()
while IFS= read -r source || [[ -n $source ]]; do
  [[ -z $source ]] && continue
  if [[ $mode == baseline && $source == src/polymesh/algorithms/uv_unwrap.cc ]]; then continue; fi
  test -s "$source"
  object="$build_dir/core-${#core_objects[@]}.o"
  c++ "${flags[@]}" -c "$source" -o "$object"
  core_objects+=("$object")
done < task_support/core-sources.txt
[[ ${#core_objects[@]} -ge 4 ]]
c++ "${flags[@]}" task_support/baseline.cpp "${core_objects[@]}" -o "$build_dir/baseline"
if [[ $mode == target ]]; then
  c++ "${flags[@]}" task_support/api_consumer.cpp "${core_objects[@]}" -o "$build_dir/api-consumer"
"$build_dir/api-consumer"
test -s examples/uv_unwrap.cpp
c++ "${flags[@]}" examples/uv_unwrap.cpp "${core_objects[@]}" -o "$build_dir/example"
"$build_dir/example" "$build_dir/unwrapped.obj"
test -s "$build_dir/unwrapped.obj"
grep -q '^f ' "$build_dir/unwrapped.obj"
grep -q '^vt ' "$build_dir/unwrapped.obj"
c++ "${flags[@]}" -c task_support/driver.c -o "$build_dir/driver.o"
c++ "${flags[@]}" checks/test_uv_unwrap.cpp "$build_dir/driver.o" "${core_objects[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in cut conformal reuse; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
"$build_dir/baseline"
