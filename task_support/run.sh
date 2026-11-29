#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
[[ $mode == baseline || $mode == target ]] || exit 64
if [[ $mode == target ]]; then
  for path in task_support/ibc_cases.c common/ibc.h common/ibc.c examples/ibc_demo.c; do
    [[ -s $path ]] || { echo "MISSING_TARGET $path" >&2; exit 2; }
  done
fi
rm -rf .task-build
mkdir -p .task-build/tree
cp -R common enc dec scripts Makefile .task-build/tree/
# Only source is admitted to this new build root, even if an old local object exists.
find .task-build/tree -type f \( -name '*.o' -o -name '*.d' \) -delete
mkdir -p .task-build/tree/build
make -C .task-build/tree -j4 ARCH=generic CFLAGS='-std=c99 -O2 -I common'
cp .task-build/tree/build/Thorenc .task-build/Thorenc
cp .task-build/tree/build/Thordec .task-build/Thordec
cc -std=c99 -O2 task_support/fixture.c -o .task-build/fixture
if [[ $mode == target ]]; then
  objects=()
  while IFS= read -r path; do objects+=("$path"); done < <(find .task-build/tree/common .task-build/tree/enc .task-build/tree/dec -name '*.o' ! -name mainenc.o ! -name maindec.o | sort)
  cc -std=c99 -O2 -I common task_support/fixed_consumer.c examples/ibc_demo.c "${objects[@]}" -lm -o .task-build/fixed
  .task-build/fixed > .task-build/fixed.log 2>&1
  cat .task-build/fixed.log
  grep -qx 'FIXED_IBC_API_AND_EXAMPLE_COMPLETE' .task-build/fixed.log
  cc -std=c99 -O2 task_support/video_fixture.c -o .task-build/video_fixture
  .task-build/video_fixture generate .task-build/enabled.input.yuv
  .task-build/Thorenc -if .task-build/enabled.input.yuv -of .task-build/enabled.bit -rf .task-build/enabled.recon.yuv -width 256 -height 128 -n 5 -qp 24 -num_reorder_pics 0 -interp_ref 0 -cdef 0 -deblocking 1 -clpf 2 -ibc 1 -ibc_stats .task-build/enabled.enc.stats
  .task-build/Thordec .task-build/enabled.bit .task-build/enabled.decoded.yuv -ibc_stats .task-build/enabled.dec.stats
  .task-build/video_fixture check .task-build/enabled.recon.yuv .task-build/enabled.decoded.yuv .task-build/enabled.bit .task-build/enabled.enc.stats .task-build/enabled.dec.stats
  for invalid in reorder interp bitdepth value; do
    args=(-num_reorder_pics 0 -interp_ref 0 -ibc 1)
    case $invalid in
      reorder) args+=(-num_reorder_pics 1);;
      interp) args+=(-interp_ref 1);;
      bitdepth) args+=(-bitdepth 10);;
      value) args+=(-ibc 2);;
    esac
    if .task-build/Thorenc -if .task-build/enabled.input.yuv -of ".task-build/bad-$invalid.bit" -width 256 -height 128 -n 5 -cdef 0 "${args[@]}" > ".task-build/reject-$invalid.log" 2>&1; then
      echo "UNSUPPORTED_CONFIGURATION_ACCEPTED $invalid" >&2; exit 3
    fi
    cat ".task-build/reject-$invalid.log"
    [[ ! -e .task-build/bad-$invalid.bit ]]
  done
  printf THORIBC1 > .task-build/truncated.bit
  if .task-build/Thordec .task-build/truncated.bit .task-build/bad.yuv > .task-build/truncated.log 2>&1; then echo TRUNCATED_STREAM_ACCEPTED >&2; exit 4; fi
  cat .task-build/truncated.log
  .task-build/Thordec task_support/legacy.bit .task-build/legacy.decoded.yuv
  cmp task_support/legacy.yuv .task-build/legacy.decoded.yuv
  .task-build/fixture generate .task-build/off.input.yuv
  .task-build/Thorenc -if .task-build/off.input.yuv -of .task-build/off.bit -rf .task-build/off.recon.yuv -width 64 -height 64 -n 5 -qp 32 -num_reorder_pics 0 -cdef 0 -ibc 0
  cmp task_support/legacy.bit .task-build/off.bit
  cmp task_support/legacy.yuv .task-build/off.recon.yuv
  cc -std=c99 -O2 -I . -I common -I enc -I dec task_support/ibc_cases.c task_support/driver.c $(find .task-build/tree/common .task-build/tree/enc .task-build/tree/dec -name '*.o' ! -name mainenc.o ! -name maindec.o) -lm -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in availability residual search_commit stream; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/fixture generate .task-build/input.yuv
.task-build/Thorenc -if .task-build/input.yuv -of .task-build/out.bit -rf .task-build/recon.yuv -width 64 -height 64 -n 5 -qp 32 -num_reorder_pics 0 -cdef 0
.task-build/Thordec .task-build/out.bit .task-build/decoded.yuv
.task-build/fixture compare .task-build/recon.yuv .task-build/decoded.yuv
