#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/target.cpp; fi
mkdir -p .task-build
c++ -std=c++17 -O2 -ffp-contract=off -I. checks/baseline.cpp -o .task-build/baseline
if [[ $mode == target ]]; then
  test -s src/TRBDF2Model.h
test -s examples/trbdf2.cpp
production_sources=(tests/target.cpp task_support/driver.c)
example_sources=(examples/trbdf2.cpp)
for file in src/*.cpp; do if [[ -f "$file" ]]; then production_sources+=("$file"); example_sources+=("$file"); fi; done
c++ -std=c++17 -O2 -ffp-contract=off -I. -include src/TRBDF2Model.h "${production_sources[@]}" -o .task-build/target
c++ -std=c++17 -O2 -ffp-contract=off -I. "${example_sources[@]}" -o .task-build/example
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -Eq '^DEMO frames=[1-9][0-9]* energy=[-+0-9.eE]+ tail=[-+0-9.eE]+$' .task-build/example.log
awk '$1=="DEMO" {split($2,f,"=");split($3,e,"=");split($4,t,"=");if(f[2]+0>0 && e[2]+0>0 && t[2]+0>=0)ok=1} END{exit !ok}' .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in Stages Stiff Automation; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
