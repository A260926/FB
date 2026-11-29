#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/flight_transport.cpp; fi
mkdir -p .task-build
cxx=${CXX:-c++}
flags=(-std=c++17 -O1 -pthread -I. -ICpp/Source -include cstring)
objects=()
for src in Cpp/Source/Maths.cpp Cpp/Source/Test.cpp Cpp/Source/enkiTS/TaskScheduler.cpp Cpp/Source/enkiTS/TaskScheduler_c.cpp; do
  obj=".task-build/$(basename "$src").o"
  "$cxx" "${flags[@]}" -c "$src" -o "$obj"
  objects+=("$obj")
done
if [[ $mode == target ]]; then
  test -s Cpp/Source/FlightMedium.h
test -s Cpp/Source/FlightMedium.cpp
"$cxx" "${flags[@]}" -include Cpp/Source/FlightMedium.h -c Cpp/Source/FlightMedium.cpp -o .task-build/FlightMedium.o
"$cxx" "${flags[@]}" -include Cpp/Source/FlightMedium.h task_support/api_consumer.cpp .task-build/FlightMedium.o "${objects[@]}" -o .task-build/api_consumer
.task-build/api_consumer
"$cxx" "${flags[@]}" task_support/driver.c tests/flight_transport.cpp .task-build/FlightMedium.o "${objects[@]}" -o .task-build/target
  output_log=$(mktemp "${TMPDIR:-/tmp}/flight-target-log.XXXXXX")
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in laws segments transport; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  "$cxx" "${flags[@]}" task_support/baseline.cpp "${objects[@]}" .task-build/FlightMedium.o -o .task-build/baseline
else
  "$cxx" "${flags[@]}" task_support/baseline.cpp "${objects[@]}" -o .task-build/baseline
fi
.task-build/baseline
