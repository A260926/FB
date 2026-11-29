#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/deferred_cases.cpp; fi
mkdir -p .task-build
if [[ $mode == target ]]; then
 test -s include/FastBVH/DeferredTraverser.h
 test -s examples/deferred_preview.cpp
fi
task_compile() {
 if [[ $mode == target ]]; then
  c++ -std=c++14 -O0 -g -I. -Iinclude -include include/FastBVH/DeferredTraverser.h "$@"
 else
  c++ -std=c++14 -O0 -g -I. -Iinclude "$@"
 fi
}
find include -type f -name '*.cpp' > .task-build/production-sources.txt
if [[ -d src ]]; then find src -type f -name '*.cpp' >> .task-build/production-sources.txt; fi
set --
task_object_index=0
while IFS= read -r task_source; do
 test -s "$task_source"
 task_object_index=$((task_object_index+1))
 task_object=".task-build/production-$task_object_index.o"
 task_compile -c "$task_source" -o "$task_object"
 set -- "$@" "$task_object"
done < .task-build/production-sources.txt
task_compile task_support/baseline.cpp "$@" -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++14 -O0 -g -I. -Iinclude task_support/api_probe.cpp "$@" -o .task-build/api_probe
.task-build/api_probe
task_compile examples/deferred_preview.cpp "$@" -o .task-build/preview
rm -f .task-build/deferred.ppm
.task-build/preview .task-build/deferred.ppm
test -s .task-build/deferred.ppm
task_compile task_support/driver.c tests/deferred_cases.cpp "$@" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in suspension resolution integration render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
