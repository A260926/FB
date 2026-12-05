#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/tls_audit_contract.cpp; fi
mkdir -p .task-build
objects=()
for src in *.cpp; do
  obj=".task-build/$(basename "${src%.cpp}").o"
  c++ -std=c++11 -O0 -I. -Itask_support/vendor -c "$src" -o "$obj"
  objects+=("$obj")
done
c++ -std=c++11 -O0 -I. -Itask_support/vendor task_support/baseline.cpp "${objects[@]}" -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++11 -O0 -I. -Itask_support/vendor task_support/driver.c tests/tls_audit_contract.cpp "${objects[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in pairs coordinates diagnostics; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
if [[ $mode == baseline && ! -f tls_audit.hpp ]]; then printf "CAPABILITY_GAP audit_tls_header_missing\n"; fi
if [[ $mode == target ]]; then
  c++ -std=c++11 -O0 -I. -Itask_support/vendor task_support/api_probe.cpp "${objects[@]}" -o .task-build/api_probe
  .task-build/api_probe
  c++ -std=c++11 -O0 -I. -Itask_support/vendor examples/tls_audit.cc "${objects[@]}" -o .task-build/demo
  .task-build/demo > .task-build/demo.log
  cat .task-build/demo.log
  grep -q "TLS_AUDIT_DEMO_OK" .task-build/demo.log
fi
