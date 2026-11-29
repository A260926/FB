#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/sqrt_ct_target.c; fi
mkdir -p .task-build
bash task_support/build.sh 32 "$mode"
if [[ $mode == target ]]; then
  cc -std=c11 -DMP_32BIT -DLTM_CT_AUDIT -I. task_support/driver.c tests/sqrt_ct_target.c .task-build/32/libtommath.a -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in values schedule reuse; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
cc -std=c11 -DMP_32BIT -I. task_support/baseline.c task_support/audit_noop.c .task-build/32/libtommath.a -lm -o .task-build/baseline
.task-build/baseline

bash task_support/build.sh 64 "$mode"
cc -std=c11 -DMP_64BIT -I. task_support/baseline.c task_support/audit_noop.c .task-build/64/libtommath.a -lm -o .task-build/baseline64
.task-build/baseline64
if [[ $mode == target ]]; then
  for bits in 32 64; do
    cc -std=c11 -DMP_${bits}BIT -DLTM_CT_AUDIT -Werror=implicit-function-declaration -I. task_support/api_probe.c task_support/audit_noop.c .task-build/$bits/libtommath.a -lm -o .task-build/api_probe$bits
    .task-build/api_probe$bits
  done
  cc -std=c11 -DMP_64BIT -DLTM_CT_AUDIT -I. task_support/driver.c tests/sqrt_ct_target.c .task-build/64/libtommath.a -lm -o .task-build/target64
  log64=$(mktemp)
  trap 'rm -f "$log64" "${output_log:-}"' EXIT
  set +e
  .task-build/target64 > "$log64" 2>&1
  status=$?
  set -e
  cat "$log64"
  [[ $status == 0 ]] || exit "$status"
  for group in values schedule reuse; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$log64"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$log64"
  test -s examples/sqrt_ct_demo.c
  for bits in 32 64; do
    cc -std=c11 -DMP_${bits}BIT -DLTM_CT_AUDIT -I. examples/sqrt_ct_demo.c task_support/audit_noop.c .task-build/$bits/libtommath.a -lm -o .task-build/sqrt_ct_demo$bits
    rm -f .task-build/sqrt-ct-demo$bits.log
    .task-build/sqrt_ct_demo$bits > .task-build/sqrt-ct-demo$bits.log
    cat .task-build/sqrt-ct-demo$bits.log
    grep -qx 'SQRT_CT_DEMO_OK p=17 root=2 rejected=1' .task-build/sqrt-ct-demo$bits.log
  done
fi
