#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then
  for required in include/AmbisonicTranslator.h source/AmbisonicTranslator.cpp examples/translate_recording.cpp; do
    if [[ ! -s "$required" ]]; then
      echo "REQUIRED_PRODUCTION_OR_EXAMPLE_MISSING_OR_EMPTY $required" >&2
      exit 1
    fi
  done
fi
if [[ $mode == target ]]; then test -s checks/translation_contract.cpp; fi
cmake -S . -B .task-build/lib -DBUILD_SHARED_LIBS=OFF -DHAVE_MIT_HRTF=ON -DCMAKE_DISABLE_FIND_PACKAGE_MySofa=ON -DBUILD_TESTING=OFF
cmake --build .task-build/lib -j 2
c++ -std=c++14 -Iinclude -I.task-build/lib/include checks/baseline.cpp .task-build/lib/libspatialaudio.a -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++14 -I. -Iinclude -I.task-build/lib/include -x c++ task_support/driver.c checks/translation_contract.cpp -x none .task-build/lib/libspatialaudio.a -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in kernel spatial history render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
  c++ -std=c++14 -Iinclude -I.task-build/lib/include examples/translate_recording.cpp .task-build/lib/libspatialaudio.a -o .task-build/example
  .task-build/example > .task-build/example.log 2>&1
  cat .task-build/example.log
  grep -Eq "^TRANSLATION_RENDER_OK frames=[1-9][0-9]*$" .task-build/example.log
fi
.task-build/baseline
