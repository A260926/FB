#!/bin/bash
# Local verification copy of task_support/run.sh with only the mktemp log
# path redirected inside the repo (the interactive sandbox blocks mkstemp
# under /var/folders). All build/test commands and grep checks are identical.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/svgf.cpp; fi
bash task_support/build.sh
if [[ $(uname -s) == Darwin ]]; then deadstrip=-Wl,-dead_strip; else deadstrip=-Wl,--gc-sections; fi
c++ -std=c++17 -O1 -ffunction-sections -fdata-sections -Ilibs -I. task_support/baseline.cpp .task-build/libcpu.a "$deadstrip" -pthread -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s libs/yocto/yocto_svgf.h
test -s libs/yocto/yocto_svgf.cpp
test -s examples/svgf.cpp
c++ -std=c++17 -O1 -ffunction-sections -fdata-sections -Ilibs -I. libs/yocto/yocto_svgf.cpp checks/svgf.cpp task_support/consumer.cpp -x c++ task_support/driver.c -x none .task-build/libcpu.a "$deadstrip" -pthread -o .task-build/target
c++ -std=c++17 -O1 -ffunction-sections -fdata-sections -Ilibs -I. libs/yocto/yocto_svgf.cpp examples/svgf.cpp .task-build/libcpu.a "$deadstrip" -pthread -o .task-build/example
mkdir -p .task-build/output
rm -f .task-build/output/{raw,filtered}.ppm
.task-build/example .task-build/output > .task-build/example.log
cat .task-build/example.log
grep -q "^SVGF_DEMO_COMPLETE$" .task-build/example.log
node task_support/check_images.js .task-build/output
  output_log=.task-build/target-run.log
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in moments wavelet render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
