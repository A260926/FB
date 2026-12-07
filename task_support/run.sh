#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/crossblock.c; fi
mkdir -p .task-build
cc -std=c11 -O2 -I. -c adpcm-lib.c -o .task-build/adpcm-lib.o
cc -std=c11 -O2 -I. -c adpcm-dns.c -o .task-build/adpcm-dns.o
extra_objects=(.task-build/adpcm-lib.o .task-build/adpcm-dns.o)
for source in adpcm-stream.c; do if [[ -f $source ]]; then cc -std=c11 -O2 -I. -c "$source" -o .task-build/stream.o; extra_objects+=(.task-build/stream.o); fi; done
cc -std=c11 -O2 -I. adpcm-xq.c "${extra_objects[@]}" -lm -o .task-build/adpcm-xq
cc -std=c11 -O2 -I. task_support/baseline.c .task-build/adpcm-lib.o .task-build/adpcm-dns.o -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  cc -std=c11 -O2 -I. task_support/driver.c tests/crossblock.c "${extra_objects[@]}" -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in search stream wave; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline prepare
.task-build/adpcm-xq -q -y -f -2 -b8 .task-build/input.wav .task-build/encoded.wav
.task-build/adpcm-xq -q -y .task-build/encoded.wav .task-build/decoded.wav
.task-build/baseline verify
