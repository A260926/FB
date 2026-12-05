#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
rm -rf .task-build
mkdir .task-build
compiler_pids=()
wait_compilers() {
  local build_status=0
  for compiler_pid in "${compiler_pids[@]}"; do wait "$compiler_pid" || build_status=1; done
  compiler_pids=()
  return "$build_status"
}
while IFS= read -r -d '' production_file; do
  object_name=${production_file//\//_}
  "${CXX:-c++}" -std=c++20 -O0 -g0 -I. -c "$production_file" -o ".task-build/${object_name%.cpp}.o" &
  compiler_pids+=("$!")
  if [[ ${#compiler_pids[@]} == 4 ]]; then wait_compilers; fi
done < <(find yoga -type f -name '*.cpp' -print0)
if [[ ${#compiler_pids[@]} != 0 ]]; then wait_compilers; fi
ar rcs .task-build/libyoga.a .task-build/*.o
