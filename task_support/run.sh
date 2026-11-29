#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/stereo_beam.c; fi
mkdir -p .task-build
cc -std=c99 -O2 -I. -c adpcm-lib.c -o .task-build/adpcm-lib.o
cc -std=c99 -O2 -I. -c adpcm-dns.c -o .task-build/adpcm-dns.o
objs=".task-build/adpcm-lib.o .task-build/adpcm-dns.o"
if [[ $mode == target ]]; then
  test -s adpcm-stereo.c
  cc -std=c99 -O2 -I. -c adpcm-stereo.c -o .task-build/adpcm-stereo.o
  objs="$objs .task-build/adpcm-stereo.o"
  cc -std=c99 -O2 -I. task_support/api_probe.c $objs -lm -o .task-build/api_probe
  .task-build/api_probe
  test -s examples/stereo_beam.c
  cc -std=c99 -O2 -I. examples/stereo_beam.c $objs -lm -o .task-build/example
  cc -std=c99 -O2 -I. task_support/example_check.c $objs -lm -o .task-build/example_check
  rm -f .task-build/example.ima
  .task-build/example .task-build/example.ima
  .task-build/example_check .task-build/example.ima
fi
if [[ $mode == target ]]; then
  cc -std=c99 -O2 -I. tests/stereo_beam.c task_support/driver.c $objs -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in search bitstream history; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c99 -O2 -I. task_support/baseline.c $objs -lm -o .task-build/baseline
.task-build/baseline
