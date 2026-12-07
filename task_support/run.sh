#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOFLAGS=-mod=readonly
mkdir -p .task-output
export GOCACHE="$PWD/.task-output/go-cache"
go test -count=1 -v ./app -run '^TestExistingSession$'
if [[ $mode == target ]]; then
  test -s rotation_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -tags taskfeature -race -count=1 -timeout 60s -v . -run '^(TestRotationEnvelope|TestRotationMigration|TestRotationConflict)$' >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestRotationEnvelope TestRotationMigration TestRotationConflict; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go test -count=1 ./...
if [[ $mode == target ]]; then
  test -s cmd/rotation-demo/main.go
  rm -f .task-output/rotation.json
  go run -tags taskfeature ./task_support/rotationprobe
  node task_support/run-demo.mjs
  node task_support/check-demo.mjs
fi
