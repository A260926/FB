#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/task_cases.c; fi
# On macOS the static library includes the native SecureTransport TLS backend
# (ssl/appletls.c) which references the Security/CoreFoundation frameworks.
# CMake propagates those to its own targets, but the direct c++ link commands
# below link libhv.a by hand and must list the frameworks explicitly.
case "$(uname -s)" in
  Darwin) EXTRA_LINK_LIBS="-framework CoreFoundation -framework Security" ;;
  *)      EXTRA_LINK_LIBS="" ;;
esac
cmake -S . -B .task-build/hv -DBUILD_SHARED=OFF -DBUILD_STATIC=ON -DBUILD_EXAMPLES=OFF -DBUILD_UNITTEST=OFF -DWITH_HTTP_CLIENT=OFF -DWITH_OPENSSL=OFF -DWITH_NGHTTP2=OFF -DWITH_JS=OFF -DWITH_LUA=OFF && cmake --build .task-build/hv --target hv_static -j2
if [[ $mode == target ]]; then
  c++ -std=c++11 -pthread -Iinclude -x c++ task_support/public_consumer.c -x none .task-build/hv/lib/libhv.a -pthread -lm $EXTRA_LINK_LIBS -o .task-build/public_consumer && .task-build/public_consumer && c++ -std=c++11 -pthread -Iinclude -x c++ tests/task_cases.c task_support/driver.c -x none .task-build/hv/lib/libhv.a -pthread -lm $EXTRA_LINK_LIBS -o .task-build/target && test -s examples/body_admission.cpp && c++ -std=c++11 -pthread -Iinclude examples/body_admission.cpp .task-build/hv/lib/libhv.a -pthread -lm $EXTRA_LINK_LIBS -o .task-build/example && .task-build/example > .task-build-example.log && cat .task-build-example.log && grep -q "ADMISSION_DEMO_OK" .task-build-example.log
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in normal interaction failure; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
c++ -std=c++11 -pthread -Iinclude -x c++ task_support/baseline.c -x none .task-build/hv/lib/libhv.a -pthread -lm $EXTRA_LINK_LIBS -o .task-build/baseline && .task-build/baseline
