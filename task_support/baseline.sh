#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .task-build/baseline
for name in direct_bad callback_bad snapshot_bad snapshot_safe normal_safe double_free balanced; do
  bash task_support/scan.sh "task_support/cases/$name.c" >".task-build/baseline/$name.log"
  cat ".task-build/baseline/$name.log"
  ! grep -Eq '^(syntaxError|internalError|cppcheckError|unknownMacro)\|' ".task-build/baseline/$name.log"
done
grep -q '^doubleFree|error|' .task-build/baseline/double_free.log
! grep -q '^doubleFree|' .task-build/baseline/balanced.log
for name in direct_bad callback_bad snapshot_bad snapshot_safe normal_safe; do
  ! grep -q '^asyncSignalUnsafe|' ".task-build/baseline/$name.log"
done
printf 'SIGNAL_BASELINE_COMPLETE unsafe=0 callback=0 snapshot=0 safe=0 normal=0 double_free=1 balanced=0\n'
