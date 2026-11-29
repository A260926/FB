#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/bands_contract.cpp; fi
mkdir -p .task-build
rm -f .task-build/baseline .task-build/upstream .task-build/target .task-build/consumer .task-build/preview
c++ -std=c++11 -O2 -I. baseline.cpp -o .task-build/baseline
c++ -std=c++11 -O2 -I. memory_baseline.cpp -o .task-build/memory_baseline
c++ -std=c++11 -O2 test/test.cpp -o .task-build/upstream
if [[ $mode == target ]]; then
  c++ -std=c++11 -O2 -I. tests/bands_contract.cpp task_support/driver.c -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in coverage shadow memory; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  c++ -std=c++11 -O2 -I. task_support/bands_consumer.cpp -o .task-build/consumer
  .task-build/consumer
  test -s examples/bands_preview.cpp
  c++ -std=c++11 -O2 -I. examples/bands_preview.cpp -o .task-build/preview
  preview_dir=$(mktemp -d .task-build/preview.XXXXXX)
  .task-build/preview "$preview_dir"
  for f in legacy.ppm banded.ppm; do
    test "$(head -n 1 "$preview_dir/$f")" = P6
    test "$(sed -n '2p' "$preview_dir/$f")" = '256 96'
    test "$(wc -c < "$preview_dir/$f")" -gt 73728
  done
  awk -F, 'NR>1 {if(NF!=2 || $2<0 || $2>1)exit 1;n++} END {if(n!=96)exit 1}' "$preview_dir/rows.csv"
fi
.task-build/baseline
.task-build/memory_baseline
.task-build/upstream --subset clip* --plain
.task-build/upstream --subset save_restore --plain
.task-build/upstream --subset global_composite_operation --plain
