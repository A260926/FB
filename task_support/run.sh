#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/skinning_adjoint.cpp; fi
source task_support/build.sh
if [[ $mode == target ]]; then
  test -s SkeletalAnimation/SkinningAdjoint.h
test -s SkeletalAnimation/SkinningAdjoint.cpp
test -s examples/skinning_adjoint.cpp
c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm -include SkeletalAnimation/SkinningAdjoint.h task_support/api_probe.cpp "${objects[@]}" -o .task-build/api_probe
.task-build/api_probe
c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm -include SkeletalAnimation/SkinningAdjoint.h tests/skinning_adjoint.cpp "${objects[@]}" .task-build/driver.o -o .task-build/target
c++ -std=c++17 -O1 -include cstring -I. -Ivendor/glm examples/skinning_adjoint.cpp "${objects[@]}" -o .task-build/example
.task-build/example > .task-build/example.log
cat .task-build/example.log
grep -Fxq SKINNING_ADJOINT_DEMO_OK .task-build/example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in forward key_gradients shared_chain lifetime; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
