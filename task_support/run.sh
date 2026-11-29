#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s checks/texture_fit.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O2 -I. task_support/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s sr/MipTexture.hpp
test -s sr/TextureFit.hpp
test -s sr/TextureFit.cpp
test -s examples/texture_fit.cpp
c++ -std=c++17 -O2 -I. -include sr/MipTexture.hpp -include sr/TextureFit.hpp -c sr/TextureFit.cpp -o .task-build/TextureFit.o
c++ -std=c++17 -O2 -I. task_support/api_probe.cpp .task-build/TextureFit.o -o .task-build/api_probe
.task-build/api_probe
c++ -std=c++17 -O2 -I. -x c++ task_support/driver.c checks/texture_fit.cpp -x none .task-build/TextureFit.o -o .task-build/target
c++ -std=c++17 -O2 -I. examples/texture_fit.cpp .task-build/TextureFit.o -o .task-build/example
output_dir=$(mktemp -d .task-build/demo.XXXXXX)
.task-build/example "$output_dir"
test -s "$output_dir/before.ppm"
test -s "$output_dir/after.ppm"
test -s "$output_dir/loss.csv"
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in forward adjoint ownership; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
