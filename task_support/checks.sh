#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/parallel_decode.cpp; fi
mkdir -p .task-build
arch_flags=()
cmake_arch=()
if [[ $(uname -s) == Darwin ]]; then
  cmake_arch=(-DCMAKE_OSX_ARCHITECTURES=x86_64)
  arch_flags=(-arch x86_64)
  if [[ $(uname -m) == arm64 ]]; then
    arch -x86_64 /usr/bin/true || { echo 'This SDK requires an installed x86_64 runtime on arm64 macOS.' >&2; exit 1; }
  fi
elif [[ $(uname -m) != x86_64 && $(uname -m) != amd64 ]]; then
  echo 'The supplied SDK uses x86_64 intrinsics.' >&2; exit 1
fi
cmake -S . -B .task-build/sdk -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_TOOLS=OFF -DBUILD_STATIC=ON -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON "${cmake_arch[@]}"
cmake --build .task-build/sdk --target CFHDCodecStatic -j 2
"${CXX:-c++}" "${arch_flags[@]}" -std=c++11 -ICommon task_support/baseline.cpp .task-build/sdk/libCFHDCodec.a -lpthread -lm -o .task-build/baseline
if [[ $mode == target ]]; then
  "${CXX:-c++}" "${arch_flags[@]}" -std=c++11 -I. -ICommon task_support/driver.c tests/parallel_decode.cpp .task-build/sdk/libCFHDCodec.a -lpthread -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in frames lifecycle schedule; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline 1
