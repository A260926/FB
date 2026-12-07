#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
if [[ $mode == target ]]; then test -s tests/auth_context_target.c; fi
mkdir -p .task-build
cmake -S . -B .task-build -DCMAKE_BUILD_TYPE=Release >.task-build/configure.log 2>&1
cmake --build .task-build -j 6 >.task-build/build.log 2>&1
if [[ $mode == target ]]; then
  cc -std=c99 -I. -Iinclude -Iexamples task_support/driver.c tests/auth_context_target.c examples/local_tls.c .task-build/library/libmbedtls.a .task-build/library/libmbedx509.a .task-build/library/libmbedcrypto.a .task-build/3rdparty/everest/libeverest.a .task-build/3rdparty/p256-m/libp256m.a -o .task-build/target
cc -std=c99 -DA4447_TARGET -Iinclude -Iexamples examples/policy_demo.c examples/local_tls.c .task-build/library/libmbedtls.a .task-build/library/libmbedx509.a .task-build/library/libmbedcrypto.a .task-build/3rdparty/everest/libeverest.a .task-build/3rdparty/p256-m/libp256m.a -o .task-build/policy_target
test -s examples/context_usage.c
cc -std=c99 -Iinclude -Iexamples examples/context_usage.c examples/local_tls.c .task-build/library/libmbedtls.a .task-build/library/libmbedx509.a .task-build/library/libmbedcrypto.a .task-build/3rdparty/everest/libeverest.a .task-build/3rdparty/p256-m/libp256m.a -o .task-build/context_usage
rm -rf out
mkdir out
.task-build/policy_target fixtures/protocols.txt >out/policy.txt
for version in TLS1.2 TLS1.3; do
  grep -Fx "$version roundtrip=ok resumed=1 verify_delta=0 data=ok" out/policy.txt
  grep -Fx "$version changed_policy=rejected client_bytes=0" out/policy.txt
  grep -Fx "$version reset=unbound rebind=resumed" out/policy.txt
done
grep -Fx 'POLICY_DEMO_COMPLETE versions=2' out/policy.txt
.task-build/context_usage >out/usage.txt
grep -Fx 'CONTEXT_USAGE_COMPLETE' out/usage.txt
  output_log=$(mktemp 2>/dev/null) || output_log="${TMPDIR:-/tmp}/auth_context_target.$$.log"
  if ! (: > "$output_log" 2>/dev/null); then output_log=".task-build/target-output.$$.log"; fi
  trap 'rm -f "$output_log"' EXIT
  set +e
  .task-build/target >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in binding persistence lifecycle; do
    grep -Eq "^GROUP ${group} cases=[1-9][0-9]* checks=[1-9][0-9]* COMPLETE$" "$output_log"
  done
  grep -Eq '^TARGET_COMPLETE cases=[1-9][0-9]*$' "$output_log"
fi
.task-build/policy_demo fixtures/protocols.txt
