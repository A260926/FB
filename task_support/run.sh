#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
mkdir -p .task-build
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOFLAGS=-mod=vendor
export GOPATH="$PWD/.task-build/gopath" GOCACHE="$PWD/.task-build/gocache"
if [[ $mode == target ]]; then
  test -s internal/pkg/deferflow/analyze.go
  test -s examples/deferflow/main.go
  go list -f '{{range .GoFiles}}{{println .}}{{end}}' ./internal/pkg/deferflow | grep -qx analyze.go
fi
go build ./internal/... ./pkg/... ./cmd/...

if [[ $mode == target ]]; then
  test -s internal/pkg/deferflow/deferflow_contract_test.go
  output_log=$(mktemp)
  trap 'rm -f "$output_log"' EXIT
  set +e
  go test -count=1 -v ./internal/pkg/deferflow -run '^(TestDeferSnapshots|TestDeferOrder|TestDeferLoops)$' >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestDeferSnapshots TestDeferOrder TestDeferLoops; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
go run ./task_support/legacy
go run ./task_support/analyzer baseline
if [[ $mode == target ]]; then
  go run ./task_support/consumer
  go run ./task_support/analyzer target
  rm -f .task-build/defer-demo.txt
  go run ./examples/deferflow .task-build/defer-demo.txt
  test -s .task-build/defer-demo.txt
  grep -qx 'snapshot=1' .task-build/defer-demo.txt
  grep -qx 'capture=0' .task-build/defer-demo.txt
  grep -qx 'order_safe=0' .task-build/defer-demo.txt
  grep -qx 'order_bad=1' .task-build/defer-demo.txt
  [[ $(wc -l <.task-build/defer-demo.txt) -eq 4 ]]
  echo 'DEFER_DEMO_COMPLETE rows=4'
fi
