#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE="${TMPDIR:-/tmp}/runtime-case_d5e171e2-gocache"
:
if [[ $mode == target ]]; then
  test -s jsonrpc2/peer_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -count=1 -timeout=60s -v -run '^TestPeer(Duplex|BatchReentry|BatchSend|Shutdown)$' ./jsonrpc2 >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestPeerDuplex TestPeerBatchReentry TestPeerBatchSend TestPeerShutdown; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -count=1 -timeout=30s -v -run '^TestBaselineBaselineSingleAndBatch$' ./jsonrpc2
