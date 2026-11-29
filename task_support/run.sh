#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/hit_snapshot.c; fi
source task_support/build.sh "$mode"
if [[ $mode == target ]]; then
  cc "${task_cflags[@]}" task_support/api_consumer.c "${task_libs[@]}" -o .task-build/api_consumer
.task-build/api_consumer
test -s examples/hit_preview.c
cc "${task_cflags[@]}" examples/hit_preview.c "${task_libs[@]}" -o .task-build/hit_preview
cc -std=c99 task_support/check_preview.c -o .task-build/check_preview
preview_dir=$(mktemp -d .task-build/preview.XXXXXX)
.task-build/hit_preview "$preview_dir/hit.pgm"
.task-build/check_preview "$preview_dir/hit.pgm"
cc "${task_cflags[@]}" task_support/driver.c tests/hit_snapshot.c "${task_libs[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in source_clusters frame_geometry ownership; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
