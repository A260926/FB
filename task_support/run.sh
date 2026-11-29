#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s task_tests/tmmbr.cpp; fi
if [[ $mode == target ]]; then test -s liveMedia/include/RTCPBitrateController.hh; test -s liveMedia/RTCPBitrateController.cpp; fi
bash task_support/build.sh
if [[ $mode == target ]]; then
  lib=$(cat .task-build/library-path)
inc=(-IliveMedia/include -Igroupsock/include -IUsageEnvironment/include -IBasicUsageEnvironment/include -I.)
# The required new header is compiled even if the submitted tests never include it.
c++ -std=c++17 -DNO_OPENSSL=1 "${inc[@]}" -include liveMedia/include/RTCPBitrateController.hh task_support/api_probe.cpp "$lib" -lpthread -o .task-build/api_probe
.task-build/api_probe
test -s examples/tmmbr.cpp
c++ -std=c++17 -DNO_OPENSSL=1 "${inc[@]}" examples/tmmbr.cpp "$lib" -lpthread -o .task-build/example
.task-build/example
c++ -std=c++17 -DNO_OPENSSL=1 "${inc[@]}" task_support/driver.c task_tests/tmmbr.cpp "$lib" -lpthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in envelope transitions integration; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline "$mode"
