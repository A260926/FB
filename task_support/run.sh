#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s test/vertical/vertical.cpp; fi
test "$(uname -s)" = Darwin
mkdir -p .task-build
if [[ "$mode" == target ]]; then test -s src/decoder/writing_layout.hpp; test -s src/decoder/writing_layout.cpp; fi
cmake -S . -B .task-build/lib -DCMAKE_BUILD_TYPE=Release -DARIBCC_BUILD_TESTS=OFF -DARIBCC_USE_FREETYPE=OFF -DARIBCC_USE_FONTCONFIG=OFF -DARIBCC_USE_CORETEXT=ON
cmake --build .task-build/lib --clean-first -j 4
task_extra_objects=()
if [[ "$mode" == target ]]; then
  c++ -std=c++17 -Iinclude -I.task-build/lib/include -Isrc -include src/decoder/writing_layout.hpp -c src/decoder/writing_layout.cpp -o .task-build/writing_layout.o
  task_extra_objects=(.task-build/writing_layout.o)
fi
c++ -std=c++17 -Iinclude -I.task-build/lib/include -Itask_support task_support/baseline.cpp .task-build/lib/libaribcaption.a -framework CoreText -framework CoreGraphics -framework CoreFoundation -o .task-build/baseline
if [[ $mode == target ]]; then
  c++ -std=c++17 -Iinclude -I.task-build/lib/include -Itask_support task_support/api_consumer.cpp "${task_extra_objects[@]}" .task-build/lib/libaribcaption.a -framework CoreText -framework CoreGraphics -framework CoreFoundation -o .task-build/api_consumer
.task-build/api_consumer
test -s examples/vertical_preview.cpp
c++ -std=c++17 -Iinclude -I.task-build/lib/include -I. examples/vertical_preview.cpp "${task_extra_objects[@]}" .task-build/lib/libaribcaption.a -framework CoreText -framework CoreGraphics -framework CoreFoundation -o .task-build/vertical_preview
c++ -std=c++17 task_support/check_preview.cpp -o .task-build/check_preview
preview_dir=$(mktemp -d .task-build/preview.XXXXXX)
.task-build/vertical_preview "$preview_dir/vertical.pam"
.task-build/check_preview "$preview_dir/vertical.pam"
c++ -std=c++17 -I. -Iinclude -I.task-build/lib/include -x c++ task_support/driver.c test/vertical/vertical.cpp -x none "${task_extra_objects[@]}" .task-build/lib/libaribcaption.a -framework CoreText -framework CoreGraphics -framework CoreFoundation -o .task-build/target
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in axis_state vertical_pixels interop; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/baseline
