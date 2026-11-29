#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/redos_contract.c; fi
cmake -S . -B .task-build/engine -DPCRE2_BUILD_PCRE2_8=ON -DPCRE2_BUILD_PCRE2_16=OFF -DPCRE2_BUILD_PCRE2_32=OFF -DPCRE2_BUILD_PCRE2GREP=OFF -DPCRE2_BUILD_TESTS=OFF -DBUILD_SHARED_LIBS=OFF -DPCRE2_SUPPORT_JIT=OFF -DBUILD_STATIC_LIBS=ON >/dev/null
cmake --build .task-build/engine --target pcre2-8-static -j 2 >/dev/null
cc -std=c99 -O1 -I.task-build/engine/interface task_support/baseline.c .task-build/engine/libpcre2-8.a -o .task-build/baseline
if [[ $mode == target ]]; then
  libs=(.task-build/engine/libpcre2-8.a)
if [[ -s src/pcre2_redos_graph.c && -s src/pcre2_redos_search.c && -s src/pcre2_redos_verify.c ]]; then
  cmake --build .task-build/engine --target pcre2-redos -j 2
  libs=(.task-build/engine/libpcre2-redos.a "${libs[@]}")
fi
cc -std=c99 -O1 -DPCRE2_CODE_UNIT_WIDTH=8 -I. -Isrc -I.task-build/engine/interface task_support/driver.c test/redos_contract.c "${libs[@]}" -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in bytecode pumps suffix verify; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
if [[ $mode == target ]]; then
  for source in src/pcre2_redos.h src/pcre2_redos_graph.c src/pcre2_redos_search.c src/pcre2_redos_verify.c; do test -s "$source"; done
  cmake --build .task-build/engine --target pcre2-redos -j 2
  cc -std=c99 -O1 -Isrc -I.task-build/engine/interface task_support/probe.c .task-build/engine/libpcre2-redos.a .task-build/engine/libpcre2-8.a -o .task-build/probe
  .task-build/probe
  test -s examples/redos_certificate.c
  cc -std=c99 -O1 -Isrc -I.task-build/engine/interface examples/redos_certificate.c .task-build/engine/libpcre2-redos.a .task-build/engine/libpcre2-8.a -o .task-build/example
  .task-build/example > .task-build/example.log
  cat .task-build/example.log
  grep -qx 'REDOS_EXAMPLE certificate=verified finite=not_certified accepting_bypass=not_certified' .task-build/example.log
fi
.task-build/baseline
