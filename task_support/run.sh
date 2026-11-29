#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ -z ${TASK_DIGITS:-} ]]; then
  for digits in MP_32BIT MP_64BIT; do TASK_DIGITS=$digits bash task_support/run.sh "$mode"; done
  exit 0
fi
if [[ $mode == target ]]; then test -s tests/alias_fuzz_contract.c; fi
mkdir -p .task-build
: "${TASK_DIGITS:=MP_32BIT}"
make -s -j2 -f task_support/build.mk TASK_DIGITS="$TASK_DIGITS"
cc -std=c99 -O1 -D"$TASK_DIGITS" -I. task_support/baseline.c .task-build/"$TASK_DIGITS"/libtommath.a -o .task-build/baseline
if [[ $mode == target ]]; then
  for unit in model runner reduce; do
  test -s tools/alias_fuzz/$unit.c
  cc -std=c99 -O1 -D_POSIX_C_SOURCE=200809L -D"$TASK_DIGITS" -I. -c tools/alias_fuzz/$unit.c -o .task-build/af_$unit.o
done
cc -std=c99 -O1 -D"$TASK_DIGITS" -I. task_support/api_probe.c .task-build/af_*.o .task-build/"$TASK_DIGITS"/libtommath.a -o .task-build/api_probe
.task-build/api_probe
cc -std=c99 -O1 -D"$TASK_DIGITS" -I. task_support/driver.c tests/alias_fuzz_contract.c .task-build/af_*.o .task-build/"$TASK_DIGITS"/libtommath.a -o .task-build/target
test -s tools/alias_fuzz/main.c
cc -std=c99 -O1 -D"$TASK_DIGITS" -I. tools/alias_fuzz/main.c .task-build/af_*.o .task-build/"$TASK_DIGITS"/libtommath.a -o .task-build/alias-fuzz
.task-build/alias-fuzz generate 7 8 > .task-build/generated.trace
test -s .task-build/generated.trace
.task-build/alias-fuzz replay .task-build/generated.trace
test -s examples/alias_fuzz_demo.c
cc -std=c99 -O1 -D"$TASK_DIGITS" -I. examples/alias_fuzz_demo.c .task-build/af_*.o .task-build/"$TASK_DIGITS"/libtommath.a -o .task-build/demo
.task-build/demo > .task-build/demo.out
grep -qx 'ALIAS_FUZZ_DEMO clean=1' .task-build/demo.out
cat .task-build/demo.out
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in versions aliases isolation reduction; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
