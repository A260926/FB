#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 64
if [[ $mode == target ]]; then
  for path in task_support/refine_cases.cc src/xvc_common_lib/bilateral_refine.h src/xvc_common_lib/bilateral_refine.cc examples/bilateral_refine_demo.cc; do
    [[ -s $path ]] || { echo "MISSING_TARGET $path" >&2; exit 2; }
  done
fi
rm -rf .task-build
cmake -S . -B .task-build/lib -DBUILD_TESTS=OFF -DBUILD_APPS=OFF -DENABLE_ASSEMBLY=OFF -DXVC_TARGET_ARCH=ARM -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build/lib -j 4
c++ -std=c++11 -O2 -I src task_support/baseline.cc .task-build/lib/src/libxvcenc.a .task-build/lib/src/libxvcdec.a -lpthread -o .task-build/baseline
if [[ $mode == target ]]; then
  libs=(.task-build/lib/src/libxvcenc.a .task-build/lib/src/libxvcdec.a)
  c++ -std=c++11 -O2 -I src task_support/fixed_consumer.cc examples/bilateral_refine_demo.cc "${libs[@]}" -lpthread -o .task-build/fixed
  .task-build/fixed > .task-build/fixed.log 2>&1
  cat .task-build/fixed.log
  grep -qx 'FIXED_REFINE_API_AND_EXAMPLE_COMPLETE' .task-build/fixed.log
  c++ -std=c++11 -O2 -I src task_support/video_consumer.cc "${libs[@]}" -lpthread -o .task-build/video
  .task-build/video .task-build/enabled > .task-build/video.log 2>&1
  cat .task-build/video.log
  grep -qx 'FIXED_REFINE_VIDEO_COMPLETE' .task-build/video.log
  test -s .task-build/enabled.nals
  [[ $(wc -c < .task-build/enabled.decoded.yuv) == 55296 ]]
  cmp .task-build/enabled.recon.yuv .task-build/enabled.decoded.yuv
  c++ -std=c++11 -O2 -I src task_support/legacy_consumer.cc "${libs[@]}" -lpthread -o .task-build/legacy
  .task-build/legacy > .task-build/legacy.log 2>&1
  cat .task-build/legacy.log
  grep -qx 'FIXED_LEGACY_DECODE_COMPLETE' .task-build/legacy.log
  .task-build/baseline .task-build/off
  cmp task_support/legacy.nals .task-build/off.nals
  cmp task_support/legacy.yuv .task-build/off.yuv
  c++ -std=c++11 -O2 -DXVC_HIGH_BITDEPTH=1 -I . -I src task_support/refine_cases.cc task_support/driver.c .task-build/lib/src/libxvcenc.a .task-build/lib/src/libxvcdec.a -lpthread -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in matching chroma rdo_chain compat; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline .task-build/old
