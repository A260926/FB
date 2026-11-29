#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/stereo_contract.c; fi
mkdir -p .task-build
rm -f .task-build/*.o .task-build/liblc3.a .task-build/target .task-build/baseline
for f in src/*.c; do cc -std=c11 -O2 -Iinclude -Isrc -c "$f" -o ".task-build/$(basename "${f%.c}").o"; done
ar rcs .task-build/liblc3.a .task-build/*.o
if [[ $mode == target ]]; then
  cc -std=c11 -O2 -I. -Iinclude -Isrc tests/stereo_contract.c task_support/driver.c .task-build/liblc3.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in transfer history compatibility; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  cc -std=c11 -O2 -Iinclude -Isrc task_support/stereo_consumer.c .task-build/liblc3.a -lm -o .task-build/consumer
  .task-build/consumer
  test -s examples/stereo_preview.c
  cc -std=c11 -O2 -Iinclude -Isrc examples/stereo_preview.c .task-build/liblc3.a -lm -o .task-build/preview
  preview_dir=$(mktemp -d .task-build/preview.XXXXXX)
  .task-build/preview "$preview_dir"
  test "$(head -c 4 "$preview_dir/stereo.wav")" = RIFF
  test "$(wc -c < "$preview_dir/stereo.wav")" -gt 44
  test -s "$preview_dir/frames.csv"
  awk -F, 'NR>1 {if(NF<3)exit 1;n++} END {if(n<3)exit 1}' "$preview_dir/frames.csv"
fi
cc -std=c11 -O2 -Iinclude -Isrc baseline.c .task-build/liblc3.a -lm -o .task-build/baseline
.task-build/baseline
