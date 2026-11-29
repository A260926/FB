#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]]
# Always compile the current restored tree; never trust an old target or object.
rm -rf .task-build
mkdir .task-build
c++ -std=c++14 -O2 -I Sources baseline/hoa_baseline.cpp -o .task-build/baseline
.task-build/baseline
if [[ $mode == target ]]; then
  test -s Sources/Hoa_Reflection.hpp
  test -s Sources/Hoa_Reflection.cpp
  test -s examples/reflection_render.cpp
  test -s checks/reflection_contract.cpp
  for src in Sources/*.cpp; do
    c++ -std=c++14 -O2 -I . -I Sources -c "$src" -o ".task-build/$(basename "$src").o"
  done
  ar rcs .task-build/production.a .task-build/*.o
  c++ -std=c++14 -O2 -I . -I Sources task_support/fixed_consumer.cpp .task-build/production.a -o .task-build/fixed
  c++ -std=c++14 -O2 -I . -I Sources examples/reflection_render.cpp .task-build/production.a -o .task-build/render
  c++ -std=c++14 -O2 -I . -I Sources checks/reflection_contract.cpp task_support/driver.c .task-build/production.a -o .task-build/target
  .task-build/fixed | tee .task-build/fixed.log
  grep -qx "FIXED_REFLECTION_OK nonzero_impulse positive_delays feedback" .task-build/fixed.log
  rm -f .task-build/reflection.csv
  .task-build/render .task-build/reflection.csv
  .task-build/fixed .task-build/reflection.csv | tee .task-build/pcm.log
  grep -qx "FIXED_PCM_OK rows=64 channels=2 finite_nonzero" .task-build/pcm.log
  .task-build/target | tee .task-build/checks.log
  for group in projection feedback state render; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" .task-build/checks.log
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' .task-build/checks.log
fi
